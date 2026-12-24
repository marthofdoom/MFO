// cast/Equip.cpp -- the WEAPON HOLD: EquipWeapon and its weapon-style helpers,
// the T#76 force-hold ledger (g_forcedWeapon) and its lifecycle, and the FWPN
// co-save (CoSaveForcedWeapons / CoLoadForcedWeapons, whole in this file).
// Split out of the old native/Actuation*.cpp by the wave-1 subsystem-folder split
// (2026-09-24): a pure move, proven function by function with tools/splitcheck.
#include "Actuation_internal.h"
#include "EngineOps.h"     // INVARIANTS #83: every engine equip / spell-hand / draw call goes through here (main thread)
#include "Runtime.h"      // CastPathsVerified(): the ONE exact-version gate the cast paths share
#include "apmf/APMFBridge.h"   // Phase 3: APMF cast-selection assist (additive, guarded)
#include "cast/BoundKeep.h"     // the pure rule: does the conjured weapon in his hand stay
#include "ComposedCast.h" // WatchClaim/ClearWatch -- the shared [cfc] silent-claim diagnostic
                          // (feat/offense-cast-seats: reused here, NOT routed through Try())
#include "logistics/Lotd.h"   // HoldFromSale: a museum relic is never the combat pick while another weapon serves
#include "logistics/PlayerGiven.h"   // IsPlayerEquipped: a relic the player put on him stays his pick (batch L review)
#include <chrono>         // Task 2: the firing-spell gambit lock's own timestamps
#include <limits>         // rank preemption: kNoRule sentinel (numeric_limits<int>::max)

namespace MFO::Actuation {

    // T#76: the weapon a follower is being force-held on, keyed by FormID. Written
    // by EquipWeapon (the fire) and cleared by ReleaseForcedWeapon/Reconcile/
    // ClearForcedWeapons -- all on the job-worker serial tick, the same thread the
    // scheduler already drives Fire on. Persists ACROSS ticks by design -- it is
    // engine-hold bookkeeping like CombatStyle's owned-stance map, not per-scan
    // evaluator state (#22). Session-scoped: cleared on revert
    // (ClearForcedWeapons). The pointer is a weapon form, stable for the session.
    //
    // *** EVERY ACCESS TAKES g_forcedMx. *** This comment used to end "so no lock
    // (the g_followers discipline: #4)" while the very next paragraph said "guard
    // every access", and the file has been following the second one since
    // 2026-08-17 -- two rules in twelve lines, which is how an unguarded read gets
    // written in good faith (one was, in the first cut of WeaponHandExposure, and
    // the review caught it). The #4 no-lock discipline does NOT apply here, for the
    // reason the SEV-1 note below states: this map has an OFF-THREAD reader. Only
    // the WRITERS are worker-serial. Corrected 2026-09-08; do not restore the
    // no-lock claim.
    //
    // (It is also no longer read only by the save: WeaponHandExposure reads it
    // to decide the either-free hand preference.) 2026-09-13: the value is a
    // ForcedHold {right, left} -- the T#76 right hold as before plus the dual-
    // wield LEFT hold (shape: Actuation_internal.h). FWPN layout UNCHANGED.
    std::unordered_map<RE::FormID, ForcedHold> g_forcedWeapon;
    // SEV-1 (Fable 2026-08-17): the worker tick mutates this map, but the SKSE
    // SAVE callback reads it (CoSaveForcedWeapons) off that thread with no pump
    // barrier -- a concurrent insert would invalidate its iterator mid-save
    // (CTD / truncated save). Guard every access; NEVER hold it across an
    // Equip/UnequipObject engine call (the MSTK "copy then act" discipline).
    std::mutex g_forcedMx;

    namespace {

        // ── A LOCK CLEAR IN FLIGHT STAYS IN FWPN (review of ca0465c9, F1; belt and braces to kSaveGame's drain) ──
        // A release erases the hold from g_forcedWeapon at once (every reader wants "no hold" from that lap on) but, on the
        // worker, the forced unequip that clears the prevent-removal lock (ExtraCannotWear) is POSTED (INVARIANTS #83). A save
        // between the two would write the .ess with the lock on and FWPN without the hold: the load clear (CoLoadForcedWeapons)
        // only visits FWPN pairs, so the weapon would stay locked for good. So the pair is kept HERE until the posted unequip has
        // run: recorded before the posts, erased by a closure posted right behind them (FIFO: it runs after the unequips, on the
        // main thread), and CoSaveForcedWeapons writes these pairs too (FWPN layout unchanged: the same (follower, weapon) pairs;
        // the load clear only unequips a weapon that still carries the lock). Keyed by a sequence, so a second release of the
        // same follower before the first closure ran keeps its own pair. Under g_forcedMx (the save callback reads it on main).
        // Cleared with the ledger (ClearForcedWeapons): a revert drops the posted closures too (MainThread::Clear).
        struct PendingLockClear { RE::FormID follower = 0; RE::TESBoundObject* right = nullptr; RE::TESBoundObject* left = nullptr; };
        std::unordered_map<std::uint64_t, PendingLockClear> g_pendingLockClears;   // under g_forcedMx
        std::uint64_t g_pendingLockSeq = 0;                                          // under g_forcedMx

        // The forced unequip(s) that clear the lock on a released hand: left first (with its slot), then right, exactly the
        // calls the release sites made. In place (main thread / no pump) nothing is pending. Engine calls outside g_forcedMx.
        void UnequipLockedHands(RE::Actor* a_follower, RE::TESBoundObject* a_left, RE::TESBoundObject* a_right) {
            if (!a_follower || (!a_left && !a_right)) return;
            if (!RE::ActorEquipManager::GetSingleton()) return;
            const bool posted = !MainThread::EngineWritesAllowed();
            std::uint64_t seq = 0;
            if (posted) {
                std::scoped_lock lk(g_forcedMx);
                seq = ++g_pendingLockSeq;
                g_pendingLockClears[seq] = PendingLockClear{ a_follower->GetFormID(), a_right, a_left };
            }
            if (a_left)  EngineOps::Unequip(a_follower, a_left, 1, Loadout::LeftHandSlot(), true, true);
            if (a_right) EngineOps::Unequip(a_follower, a_right, 1, nullptr, true, true);
            if (posted) MainThread::Post([seq]() { std::scoped_lock lk(g_forcedMx); g_pendingLockClears.erase(seq); });
        }

        // ── WEAPON STYLE BY PERKS, the COMBAT half (2026-09-13) ──────────────
        // marth: "perks in dual wielding -> the follower dual wields; perks in
        // greatswords -> strongly prefers greatswords." EquipWeapon consumes THE
        // decision the loot/keep/buy judges already run (Logistics::
        // ComputeWeaponRoles -> WeaponRoles{preferKinds, offHand} + WeaponScore)
        // instead of re-deriving it: the pick INSIDE the ordered class is by
        // WeaponScore (damage x kStyleBias for a perk-preferred kind -- a bias,
        // never a filter; preferKinds == 0 -> the score IS the uint16 damage, so
        // the old `>=` order holds exactly); offHand == 2 fills the LEFT hand
        // with a second in-role one-hander, force-held in the same T#76 ledger
        // (ForcedHold::left); offHand == 1 puts the best carried shield there
        // (plain equip, no hold -- the dueling style keeps shields itself);
        // offHand == 0 -> the left hand is never touched. AUTHORITY ORDER is
        // unchanged: class override / stance / the equip gambits decide melee-
        // vs-ranged-vs-cast; the roles' melee CLASS is deliberately NOT a filter
        // here (the pick still spans both melee classes) so the default case
        // cannot change.
        // THE LEFT HAND DEFERS TO A CAST (heals are LEFT-only: ClaimHealCast;
        // marth 2026-09-14: "the weapon should always yield to a spell on left
        // hand"). One question (CastHandHeld, Actuation_Hands.cpp), four guards:
        // never filled while a claim/lock is live on it; never filled while a
        // LEFT gear debt is open (Loadout::OwesLeft -- a hold over an unpaid
        // debt would Debounce every later Prepare until combat end, Fable F-A);
        // a cast taking the left hand YIELDS the hold at the point of no return,
        // INSIDE Loadout::Prepare immediately before its EquipSpell (the
        // LeftHandYield callback CastOn passes -- after Prepare's own refusals,
        // never before them, Fable F1); ReconcileForcedWeapon yields the tick a
        // claim is seen live there (the ComposedCast heal path never passes
        // CastOn). Once the lock lapses AND the 5 s floor a yield stamps has
        // passed, the satisfied lap tops the hand back up.
        // KILL SWITCH: every left-hand write is gated on bWeaponStyleControl.
        // THREADING: the job-worker tick calling ActorEquipManager directly, the
        // T#76 right-hand road since v1.0.33 (#62's Post is the armor/3D case).
        // ── Tier-A EQUIP actions (§4.5) ──────────────────────────────────────
        // Equip the best weapon of a category from the follower's OWN inventory.
        // IDEMPOTENT: a no-op when already holding that category, so a persistently
        // winning rule does not re-equip every tick. Direct ActorEquipManager,
        // the same path LootEquipment uses; runs in combat, so a weapon it equips
        // can coexist with a left-hand spell but is NOT tracked by Loadout's hand
        // ledger -- acceptable because equip and cast are alternative gambits
        // (first-match-wins fires only one per tick).

        // THE inventory-side decision, read off the same g_followers record the
        // Scheduler drives this tick from (worker-serial, #4 -- GetBaseClass's
        // own path). No record (Fire is public) -> default roles: no votes.
        Logistics::CombatWeaponStyle WeaponRolesFor(RE::Actor* a_follower) {
            const auto it = g_followers.find(a_follower->GetFormID());
            if (it == g_followers.end()) return {};
            return Logistics::CombatStyleFor(a_follower, it->second);
        }

        // Sword / dagger / war axe / mace (TESObjectWEAP's own WEAPON_TYPE tests)
        // -- what a left hand can pair with. Not 2H, bow, crossbow, staff, fists.
        bool IsOneHandMelee(const RE::TESObjectWEAP* a_w) {
            return a_w && (a_w->IsOneHandedSword() || a_w->IsOneHandedDagger() ||
                           a_w->IsOneHandedAxe()   || a_w->IsOneHandedMace());
        }

        // Two-hander / bow / crossbow: a RIGHT-hand weapon that occupies the LEFT hand
        // too (the same set Loadout's IsTwoHanded stows and EquipAuthority's
        // rightTwoHanded names). Review round 2: such a hold is on the left hand's
        // gambit-order ledger as much as a dual-wield left hold is.
        bool TakesBothHands(const RE::TESForm* a_form) {
            const auto* w = a_form ? a_form->As<RE::TESObjectWEAP>() : nullptr;
            return w && (w->IsTwoHandedSword() || w->IsTwoHandedAxe() || w->IsBow() || w->IsCrossbow());
        }

        // LOTD MUSEUM RELIC (field 2026-09-26, MFO-B126): a weapon base this follower
        // covers for the museum (Lotd::HoldFromSale -- the Economy / SwapUp "never sell"
        // test). It is carried to be DEPOSITED, not fought with: Cicero's looted relic
        // two-hander out-scored his swords and every melee gambit force-held it until the
        // deposit, six hours of game time later. WORKER ROAD: HoldFromSale reads the
        // worker-only needs cache (Lotd.cpp FreshNeeds); EquipWeapon and its helpers run
        // on the Scheduler's worker tick (worker-serial with the logistics service, the
        // same road SwapUp calls it from). False whenever LOTD awareness is off.
        // A relic the PLAYER put on him in the trade / gift menu (PlayerGiven, review of
        // 93613c4 SEV-3) is NOT excluded: the player's choice to fight with it stands, so
        // it competes in the ordinary pool and a held one is never swapped out.
        bool IsMuseumRelic(RE::Actor* a_follower, RE::TESObjectWEAP* a_w) {
            return a_w && Lotd::HoldFromSale(a_follower->GetFormID(), a_w) &&
                   !PlayerGiven::IsPlayerEquipped(a_follower->GetFormID(), a_w->GetFormID());
        }

        // Best carried one-hander for the LEFT hand by the SAME WeaponScore, that
        // is NOT the right hand's only instance (a different form, or a second
        // copy: count >= 2 -- with ONE copy the engine would MOVE it out of the
        // right hand). Same eligibility as the right: no staff, no non-playable
        // creature gear, daggers only for a bMageDaggersOnly base mage.
        RE::TESObjectWEAP* PickOffHandWeapon(RE::Actor* a_follower, const Logistics::CombatWeaponStyle& a_roles,
                                             bool a_daggerMelee, const RE::TESObjectWEAP* a_right) {
            RE::TESObjectWEAP* best = nullptr; float bestScore = 0.0f;
            for (auto& [obj, data] : InvSnap::Items(a_follower)) {
                if (!obj || data.first <= 0) continue;
                auto* w = obj->As<RE::TESObjectWEAP>();
                if (!w || w->IsStaff() || !IsOneHandMelee(w)) continue;
                if ((w->GetFormFlags() & (1u << 2)) != 0) continue;   // non-playable: invisible on a humanoid
                if (a_daggerMelee && w->GetWeaponType() != RE::WEAPON_TYPE::kOneHandDagger) continue;
                if (w == a_right && data.first < 2) continue;         // the right hand's only copy
                if (IsMuseumRelic(a_follower, w)) continue;           // LOTD: carried for the museum (no fallback: the left is optional)
                if (Logistics::NeverWieldWeaponFor(a_follower, w, data.second.get())) continue;   // MFO-B308: keep but never wield
                const float score = Logistics::CombatWeaponScore(a_roles, w);
                if (!best || score >= bestScore) { bestScore = score; best = w; }
            }
            return best;
        }

        // The best carried shield by armor rating, or nullptr. A museum relic shield he
        // can ship is never picked (museum priority, 2026-09-28: the IsMuseumRelic rule
        // for the off hand -- the shield is optional, so there is no fallback to it),
        // unless the PLAYER gave it / put it on him (PlayerGiven, as IsMuseumRelic).
        RE::TESObjectARMO* PickShield(RE::Actor* a_follower) {
            RE::TESObjectARMO* best = nullptr; float bestAr = 0.0f;
            for (auto& [obj, data] : InvSnap::Items(a_follower)) {
                if (!obj || data.first <= 0) continue;
                auto* a = obj->As<RE::TESObjectARMO>();
                if (!a || !a->IsShield()) continue;
                if ((a->GetFormFlags() & (1u << 2)) != 0) continue;   // non-playable
                // Only while the relic can be SHIPPED (review SEV-4 on f2c8e2b): an
                // enabled act.loot_museum rule and a runnable deposit (KeepForDeposit),
                // else the shield is his to use. g_followers is worker-serial here (#4).
                if (const auto fit = g_followers.find(a_follower->GetFormID());
                    fit != g_followers.end() && Lotd::KeepForDeposit(a_follower, fit->second, a) &&
                    !PlayerGiven::IsPlayerGiven(a_follower->GetFormID(), a->GetFormID()))
                    continue;                                           // LOTD: carried for the museum
                const float ar = a->GetArmorRating();
                if (!best || ar >= bestAr) { bestAr = ar; best = a; }
            }
            return best;
        }

        // SHIELD EQUIP ON THE MAIN THREAD (Fable F3 on f771399, #62): an ARMOR
        // equip from this job worker races the render thread's 3D rebuild (the
        // invisible-head class of bug) -- the same reason Logistics_Loot.cpp's
        // equipIt hop exists. Capture FormIDs only, never the worker's Actor*/
        // item pointers; re-resolve on the frame that runs; null-check both. A
        // plain equip, no ledger entry: the AI keeps shields on its own. VR (no
        // pump): the inline call, as the loot precedent does.
        //
        // THE SHIELD CARRIES THE EQUIP RULE'S RANK (MFO-B186, marth's ruling "Gambit
        // order wins ... a poorly ordered gambit board shouldn't be rescued
        // programmatically"). The top-up shield is never a ledger hold (the AI keeps
        // shields on its own, and ForcedHold::left is a co-saved WEAPON hold), so it
        // gets its own IN-MEMORY rank record: the shield's FormID and g_firingRule,
        // stamped here and re-stamped on every satisfied lap (EquipWeapon's RANK STAMP).
        // LeftHoldRule reads it, but only while that shield is STILL the object in the
        // left hand, so a heal ranked BELOW the equip rule no longer displaces it and a
        // heal ranked above still does, exactly like a weapon hold. Not co-saved, so
        // FWPN is untouched. Guarded by g_forcedMx like the ledger beside it.
        struct ShieldRank { RE::FormID shield = 0; int rule = kNoRule; };
        std::unordered_map<RE::FormID, ShieldRank> g_shieldRank;   // under g_forcedMx
        void StampShieldRank(RE::FormID a_follower, RE::FormID a_shield) {
            std::scoped_lock lk(g_forcedMx);
            g_shieldRank[a_follower] = { a_shield, g_firingRule };
        }
        // a_logWhy (optional, a string literal) names the `[equip] ... GAMBIT equip shield`
        // line. It is logged HERE, after the re-resolve null checks, so the line only claims
        // an equip that was actually issued (MFO-B22), never one the closure dropped.
        void EquipShieldOnMain(RE::FormID a_follower, RE::FormID a_shield, const char* a_logWhy = nullptr) {
            // EQUIP-SELF-VIOLATIONS (marth 2026-10-13: "a claim binds its owner"): a shield MFO's OWN
            // declaration denies (EquipAuthority.cpp noShieldUser) is never equipped by MFO -- Harbinger
            // would refuse it. False without a claim / before a declaration went out, so the legacy road
            // and a perk-voted shield user are unchanged.
            if (APMFBridge::EquipAuthorityDenies(a_follower, APMF_API::kEquipCat_Shield)) {
                spdlog::info("[equip] {:08X}: shield {:08X} NOT equipped -- the Shield category is denied by MFO's "
                             "own equip declaration", a_follower, a_shield);
                return;
            }
            StampShieldRank(a_follower, a_shield);
            // WEIGHTING W1 (marth 2026-10-12, "Direct equip is going"): with Harbinger at ABI >= 22 the
            // shield is NOT equipped here. It is a one-shot ch.17 placement (Harbinger's equip pass puts it
            // on) and, in combat, part of the ch.26 preference (ShieldTopUpFor). The caller re-declares.
            if (WeighingEquips()) {
                WantPlacement(a_follower, a_shield, APMF_API::kEquipSlot_Left,
                              a_logWhy ? a_logWhy : "gambit shield by perks");
                return;
            }
            auto doEquip = [a_follower, a_shield, a_logWhy]() {
                auto* fol  = RE::TESForm::LookupByID<RE::Actor>(a_follower);
                auto* form = RE::TESForm::LookupByID(a_shield);
                auto* item = form ? form->As<RE::TESBoundObject>() : nullptr;
                if (auto* eq = RE::ActorEquipManager::GetSingleton(); fol && item && eq) {
                    EngineOps::Equip(fol, item);
                    if (a_logWhy)
                        spdlog::info("[equip] {:08X}: GAMBIT equip shield '{}' ({})", a_follower,
                                     item->GetName() ? item->GetName() : "?", a_logWhy);
                }
            };
            if (MainThread::IsInstalled()) MainThread::Post(doEquip);
            else                           doEquip();
        }

        // THE LAST REFUSAL REASON LOGGED PER FOLLOWER (Deck 2026-09-14 finding,
        // round 2 of feat/mfo-1.5.97-pass): `[equip] ... + off-hand 'Ebony Dagger'
        // (dual wield by perks)` printed five times with ZERO `[hold]` lines --
        // EquipLeftHeld returned false every time (LeftHandSlot() was null on
        // 1.6.1170, see Loadout.cpp) and nothing said so. Principle 7: a refused
        // precondition is an ERROR line, once per follower per reason (a repeat of
        // the same reason is silent until it changes or a hold succeeds, which
        // clears the entry). Worker-serial, no lock (#4, as g_offHandRetryAt: both
        // call sites are EquipWeapon on the job worker).
        std::unordered_map<RE::FormID, const char*> g_leftHeldRefusal;

        // Put a_weap in the LEFT hand force-held and record ForcedHold::left. Map
        // under the lock, engine calls outside it (the SEV-1 discipline). A
        // different weapon already held there is force-unequipped first, as the
        // right-hand path swaps its own lock. false = a precondition failed (no
        // manager / no left slot form / no weapon), NO write to the ledger, an
        // error line naming the precondition (rate-limited above), and a_whyNot
        // (if given) set to that name so the caller's own line can say it too.
        //
        // LEGACY ONLY (APMF absent / the equip authority not live): under the
        // authority the caller writes the ledger through RecordLeftHold below and
        // APMF places the weapon in the LEFT hand itself (ABI v8 SetEquipSetEx,
        // kEquipSlot_Left); no engine call of MFO's is made.
        bool EquipLeftHeld(RE::Actor* a_follower, RE::TESObjectWEAP* a_weap,
                           const char** a_whyNot = nullptr) {
            auto* mgr  = RE::ActorEquipManager::GetSingleton();
            auto* slot = Loadout::LeftHandSlot();
            const char* why = !a_follower ? "follower"
                            : !mgr        ? "equip manager"
                            : !slot       ? "left slot form (Loadout::LeftHandSlot())"
                            : !a_weap     ? "weapon"
                            : nullptr;
            if (why) {
                if (a_whyNot) *a_whyNot = why;
                if (a_follower) {
                    const auto fid = a_follower->GetFormID();
                    auto it = g_leftHeldRefusal.find(fid);
                    if (it == g_leftHeldRefusal.end() || it->second != why) {
                        g_leftHeldRefusal[fid] = why;
                        spdlog::error("[hold] {:08X}: EquipLeftHeld REFUSED -- {} null; the off-hand "
                                      "'{}' is NOT held (logged once per reason)", fid, why,
                                      a_weap && a_weap->GetName() ? a_weap->GetName() : "?");
                    }
                } else {
                    spdlog::error("[hold] EquipLeftHeld REFUSED -- follower null");
                }
                return false;
            }
            const auto id = a_follower->GetFormID();
            g_leftHeldRefusal.erase(id);   // a success re-arms the once-per-reason line
            RE::TESBoundObject* oldLeft = nullptr;
            {
                std::scoped_lock lk(g_forcedMx);
                if (auto it = g_forcedWeapon.find(id); it != g_forcedWeapon.end() &&
                    it->second.left && it->second.left != a_weap)
                    oldLeft = it->second.left;
            }
            if (oldLeft)   // the LEFT slot, as every left-hand unequip (F4 parity)
                EngineOps::Unequip(a_follower, oldLeft, 1, slot, true, true);
            EngineOps::Equip(a_follower, a_weap, 1, slot, true, true);
            {
                std::scoped_lock lk(g_forcedMx);
                g_forcedWeapon[id].left = a_weap;
                g_forcedWeapon[id].forcedLeft = true;   // the legacy prevent-removal lock (runtime only)
            }
            return true;
        }

        // Defined in the anon namespace below EquipWeapon (its doc is there): the
        // two-hop left-hand readback. Under the authority it is the probe's proof
        // that APMF's `hand=left` equip reached the engine (criterion 7).
        void LogLeftHandReadback(RE::FormID a_id);

        // ── APMF EQUIP AUTHORITY: the LEFT hold WITHOUT an engine call (ABI v8) ──
        // Under the authority MFO no longer force-equips either hand: the ledger
        // is written (it stays the source of truth the declaration reads --
        // RefreshEquipDeclaration declares .right as kEquipSlot_Right and .left
        // as kEquipSlot_Left) and APMF's own pass places each weapon in the hand
        // the entry names. The ONE engine call kept is the force-UNEQUIP of a
        // DIFFERENT weapon MFO itself had locked in the left (a hold placed by the
        // legacy path before the authority went live): a prevent-removal lock is
        // MFO's own, APMF's non-forced equip cannot displace through it, and
        // unequips are never seated. Returns the old hold it cleared, or nullptr.
        RE::TESBoundObject* RecordLeftHold(RE::Actor* a_follower, RE::TESObjectWEAP* a_weap) {
            if (!a_follower || !a_weap) return nullptr;
            const auto id = a_follower->GetFormID();
            g_leftHeldRefusal.erase(id);
            RE::TESBoundObject* oldLeft = nullptr;
            {
                std::scoped_lock lk(g_forcedMx);
                auto& hold = g_forcedWeapon[id];
                if (hold.left && hold.left != a_weap) oldLeft = hold.left;
                hold.left = a_weap;
                hold.forcedLeft = false;   // placed by Harbinger's ch.17 pass, non-forced
            }
            if (oldLeft)
                if (auto* mgr = RE::ActorEquipManager::GetSingleton())
                    EngineOps::Unequip(a_follower, oldLeft, 1, Loadout::LeftHandSlot(), true, true);
            return oldLeft;
        }

        // Declare this follower's worn set from the ledger as it stands NOW
        // (the FollowerState read off g_followers, worker-serial like
        // WeaponRolesFor; a_leftReserved from the lock/claim the equip side
        // already yields to). THE COMBAT ROAD: judgeArmor=false -- legacy never
        // wears armor in combat, so the worn armor is declared as is (F9). No
        // forced re-issue exists (F3): the declaration changes when the ledger
        // does, and APMF places the hands the entries name (ABI v8).
        // MFO-B41 (round 4): the ledger as this road last declared it, per
        // follower. A lap whose ledger is UNCHANGED but whose weapon is in
        // NEITHER hand (something un-seated took it off; the equip rule Fired
        // again) would compare equal and send nothing -- so the change detector
        // is dropped first and the same set goes out again, which is APMF's
        // "give it back". Worker-serial (#4), cleared with the ledger.
        std::unordered_map<RE::FormID, std::pair<RE::FormID, RE::FormID>> g_lastLedgerDeclared;
        // ... throttled to APMF's own 3 s per-item re-issue hold, so a weapon the
        // engine keeps taking back off (observe mode) costs one re-send per 3 s,
        // never one per lap.
        std::unordered_map<RE::FormID, std::chrono::steady_clock::time_point> g_lastB41At;
        constexpr auto kB41Hold = std::chrono::seconds(3);

        // The live bound-weapon set as this road last saw it, per follower --
        // ReconcileForcedWeapon compares against it every in-combat lap so a
        // Bound Sword the AI (or MFO) just cast, and its expiry, each trigger ONE
        // re-declaration (the set itself is rebuilt by Logistics). Worker-serial.
        std::unordered_map<RE::FormID, std::vector<RE::FormID>> g_boundSeen;
        // The bound weapon in his hand and whether it has served a rule of its OWN kind (cast/BoundKeep.h). Worker-serial; an entry goes
        // on the first lap with none in hand (ReconcileForcedWeapon).
        std::unordered_map<RE::FormID, BoundKeep::Served> g_boundServed;
        // The last equip asking (rule and kind), on every road, the satisfied one included: what Served::prior is taken from.
        // Worker-serial; reset by ForgetEquipAsk (rule known false, hold released or unranked), cleared with the ledger.
        std::unordered_map<RE::FormID, BoundKeep::Ask> g_lastEquipAsk;
        void ForgetEquipAsk(RE::FormID a_follower) { BoundKeep::Forget(g_lastEquipAsk, g_boundServed, a_follower); }

        // The live BOUND weapon in either of his hands, or null. The bound test is
        // the one shared reader, Logistics::LiveBoundWeapons (the set rule 1b
        // declares from). A bound weapon is DESTROYED when anything replaces it, so
        // nothing on this road may declare a carried weapon over it while it lives.
        RE::TESObjectWEAP* BoundWeaponInHand(RE::Actor* a_follower) {
            const auto bound = Logistics::LiveBoundWeapons(a_follower);
            if (bound.empty()) return nullptr;
            for (const bool left : { false, true }) {
                auto* held = a_follower->GetEquippedObject(left);
                auto* w = held ? held->As<RE::TESObjectWEAP>() : nullptr;
                if (w && std::binary_search(bound.begin(), bound.end(), w->GetFormID())) return w;
            }
            return nullptr;
        }

        void DeclareFromLedger(RE::Actor* a_follower, const char* a_why) {
            if (!a_follower) return;
            const auto id = a_follower->GetFormID();
            const auto it = g_followers.find(id);
            if (it == g_followers.end()) return;
            RE::FormID right = 0, left = 0;
            int holdRule = kNoRule;
            {
                std::scoped_lock lk(g_forcedMx);
                if (auto h = g_forcedWeapon.find(id); h != g_forcedWeapon.end()) {
                    right = h->second.right ? h->second.right->GetFormID() : 0;
                    left  = h->second.left  ? h->second.left->GetFormID()  : 0;
                    holdRule = h->second.rule;
                }
            }
            // MFO-B41: unchanged ledger + its weapon in neither hand -> re-send.
            // RETIRED under WEIGHTING (W1): that loop re-asserts the ledger against the engine's SCORED
            // re-pick every 3 s, which the weighting rule forbids. With ch.26 the pick is lifted instead, and
            // a scored miss of ~2 s escalates ONCE (cast/EquipWeigh.cpp ServicePreference, D4).
            const bool weighing = WeighingEquips();
            if (auto prev = g_lastLedgerDeclared.find(id);
                !weighing && prev != g_lastLedgerDeclared.end() && prev->second == std::make_pair(right, left)) {
                auto* hr = a_follower->GetEquippedObject(false);
                auto* hl = a_follower->GetEquippedObject(true);
                const auto heldId = [](RE::TESForm* f) { return f ? f->GetFormID() : 0u; };
                // A hand a live bound weapon took is not "gone": re-sending there
                // puts the carried weapon back over it and destroys it.
                auto* bw = BoundWeaponInHand(a_follower);
                const bool bwBoth = bw && TakesBothHands(bw);
                const bool rightGone = right && heldId(hr) != right && heldId(hl) != right && !bwBoth && !(bw && hr == bw);
                const bool leftGone  = left  && heldId(hl) != left  && heldId(hr) != left  && !bwBoth && !(bw && hl == bw);
                const auto now = std::chrono::steady_clock::now();
                auto at = g_lastB41At.find(id);
                if ((rightGone || leftGone) && (at == g_lastB41At.end() || now - at->second >= kB41Hold)) {
                    g_lastB41At[id] = now;
                    Logistics::ResendEquipDeclaration(id);
                    spdlog::info("[equip-auth] {:08X}: ledger weapon in neither hand -- re-declaring (MFO-B41)", id);
                }
            }
            g_lastLedgerDeclared[id] = { right, left };
            Logistics::RefreshEquipDeclaration(a_follower, it->second, right, left,
                                               LeftReservedForCast(a_follower, holdRule),
                                               /*judgeArmor*/false, a_why);
            if (weighing) RefreshPreference(a_follower, a_why);   // ch.26: the same ledger, as a preference
        }

        // Off-hand TOP-UP cadence on the equip rule's SATISFIED lap (the AI drew
        // the sword at combat start, or a cast just gave the left back): the
        // answer costs an inventory walk, so it is asked at most once per
        // follower per kOffHandRetry. A yield RE-STAMPS this to now + kOffHandRetry
        // (a FLOOR, principle 9 -- Fable F1 on f771399): a hand a cast freed
        // refills no sooner than 5 s after the yield, so a persistently refused
        // cast can cost at most one weapon<->spell flicker per 5 s, never one per
        // lap. Worker-serial, no lock (#4, as g_castLock). Cleared with the
        // ledger; erased on release so the next combat starts fresh.
        std::unordered_map<RE::FormID, std::chrono::steady_clock::time_point> g_offHandRetryAt;
        constexpr auto kOffHandRetry = std::chrono::seconds(5);

    }

    // The silver gambit's road to the same declaration (cast/EquipSilver.cpp, ClickUp 86e3p2gp9).
    void DeclareLedger(RE::Actor* a_follower, const char* a_why) { DeclareFromLedger(a_follower, a_why); }

        Outcome EquipWeapon(RE::Actor* a_follower, bool a_ranged) {
            // BOTH HANDS decide "already holding" (T#75). The old guard read only
            // the RIGHT hand -- but a caster keeps a SPELL there, so the melee
            // weapon her off-hand still held was invisible to it and a
            // persistently-winning equip rule re-equipped the SAME weapon every
            // service tick (deck, Serana: 'Ebony Tanto' at gambit cadence,
            // visible weapon thrash while her own AI fought back for the
            // spell). The rule's goal is a weapon CATEGORY in hand -- EITHER
            // hand satisfies it.
            // marth: a base MAGE's melee sidearm is a DAGGER -- the same base-class
            // rule the loot path uses (#65 combatClassOverride==3/Cast, gated by
            // bMageDaggersOnly). For such a follower a MELEE equip order means a
            // dagger specifically: a looted sword/mace he still owns must NOT count
            // as "already holding the category" (else the satisfied NoOp below keeps
            // him on it forever) and must NOT win the draw. baseClass read on the
            // worker's g_followers-serial path (same as Scheduler / Actuation:25).
            // v1.1: actor-keyed g_followers find + combatClassOverride read == the
            // general GetBaseClass primitive (byte-identical; same serial-worker path).
            const std::uint8_t baseClass = Followers::GetBaseClass(a_follower);
            // Read the asking before this one and record this one, ahead of every return below.
            const BoundKeep::Ask asking{ g_firingRule, a_ranged };
            const BoundKeep::Ask lastAsk = std::exchange(g_lastEquipAsk[a_follower->GetFormID()], asking);
            const bool daggerMelee = !a_ranged && baseClass == 3 && Config::g_mageDaggersOnly.load();
            const auto holdsCategory = [a_ranged, daggerMelee](RE::TESForm* a_held) {
                auto* w = a_held ? a_held->As<RE::TESObjectWEAP>() : nullptr;
                if (!w || w->IsStaff()) return false;
                if ((w->IsBow() || w->IsCrossbow()) != a_ranged) return false;
                return !daggerMelee || w->GetWeaponType() == RE::WEAPON_TYPE::kOneHandDagger;
            };
            // TRANSPARENT (satisfied): the rule's goal already holds, so
            // the scan falls past it -- AND the scheduler reads this
            // exact shape (transparent NoOp on an equip action) as the
            // H2 hand-claim: a lower CONTRADICTORY equip is skipped
            // without firing, so fall-through cannot manufacture the
            // melee<->ranged thrash of GAMBIT_FLOWS D4.
            RE::TESForm* const heldRight = a_follower->GetEquippedObject(false);
            RE::TESForm* const heldLeft  = a_follower->GetEquippedObject(true);
            // THE PICK'S ELIGIBILITY (shared by the pick loop below and the relic test
            // here): no staff, no NON-PLAYABLE (record-header flag bit 2) creature/
            // automaton gear -- it fires but is INVISIBLE on a humanoid (same check as
            // Logistics' IsCreatureWeapon; loot never stocks these, but a player-given
            // stray must not win the combat equip either) -- the rule's category, and
            // daggers only for a base MAGE's melee (see holdsCategory above).
            const auto eligible = [a_ranged, daggerMelee](RE::TESObjectWEAP* w) {
                if (!w || w->IsStaff()) return false;
                if ((w->GetFormFlags() & (1u << 2)) != 0) return false;
                if ((w->IsBow() || w->IsCrossbow()) != a_ranged) return false;
                return !daggerMelee || w->GetWeaponType() == RE::WEAPON_TYPE::kOneHandDagger;
            };
            // LOTD (MFO-B126): a held MUSEUM RELIC does not satisfy the rule while he
            // carries another eligible weapon of the category -- whoever put it in the
            // hand (his own AI in an unowned hand, or an MFO hold from before this fix
            // restored by the FWPN co-save). The pick below then replaces it (the
            // "DIFFERENT weapon may still be locked" release handles an old lock). A
            // relic that is his ONLY weapon of the category still satisfies.
            // ROUND 3 (positive proof): swap only a relic that HIS AI put on
            // (PlayerGiven::IsAiEquipped) or that an MFO hold names (an FWPN hold from
            // before the fix). Anything else -- including every AI-equipped relic
            // after a load, since the AI-equip mark is not saved -- is left in his
            // hand (fails closed). A relic the PLAYER gave him (PlayerGiven, SAVED in
            // 'PGIV' since 86e3faccn) is never swapped out, whatever holds it.
            const auto heldHold = ForcedHoldFor(a_follower->GetFormID());
            const auto relicWithAlternative = [&](RE::TESForm* a_held) {
                auto* hw = a_held ? a_held->As<RE::TESObjectWEAP>() : nullptr;
                if (!hw || !IsMuseumRelic(a_follower, hw)) return false;
                const RE::FormID hb = hw->GetFormID();
                if (PlayerGiven::IsPlayerGiven(a_follower->GetFormID(), hb)) return false;
                if (!PlayerGiven::IsAiEquipped(a_follower->GetFormID(), hb) &&
                    heldHold.first != hb && heldHold.second != hb) return false;
                for (auto& [obj, data] : InvSnap::Items(a_follower)) {
                    if (!obj || data.first <= 0) continue;
                    auto* w = obj->As<RE::TESObjectWEAP>();
                    if (w && w != hw && eligible(w) && !IsMuseumRelic(a_follower, w) &&
                        !Logistics::NeverWieldWeaponFor(a_follower, w, data.second.get())) return true;
                }
                return false;
            };
            // RANGED AMMO TERM on the satisfied test (marth 2026-10-01): a ranged weapon held with NO
            // matching ammo carried does not satisfy the rule while another eligible ranged weapon
            // has some -- otherwise the pick below (which ranks that one first) never runs and the
            // empty bow stays drawn. Walks the pack only when a ranged weapon is actually held.
            const auto emptyWhileAmmoElsewhere = [&](RE::TESForm* a_held) {
                auto* hw = (a_ranged && a_held) ? a_held->As<RE::TESObjectWEAP>() : nullptr;
                if (!hw) return false;
                const Logistics::CombatAmmo have = Logistics::CombatAmmoOwned(a_follower);
                if (have.For(hw) > 0) return false;
                for (auto& [obj, data] : InvSnap::Items(a_follower)) {
                    if (!obj || data.first <= 0) continue;
                    auto* w = obj->As<RE::TESObjectWEAP>();
                    if (w && w != hw && eligible(w) && !IsMuseumRelic(a_follower, w) && have.For(w) > 0 &&
                        !Logistics::NeverWieldWeaponFor(a_follower, w, data.second.get())) return true;
                }
                return false;
            };
            const bool rightSatisfies = holdsCategory(heldRight) && !relicWithAlternative(heldRight) &&
                                        !emptyWhileAmmoElsewhere(heldRight);
            const bool leftSatisfies  = holdsCategory(heldLeft) && !relicWithAlternative(heldLeft) &&
                                        !emptyWhileAmmoElsewhere(heldLeft);
            // A LIVE BOUND WEAPON IN HAND. Of the rule's own kind it satisfies it
            // (whatever the mage-dagger or ammo terms say: he conjured it on
            // purpose). Of the OTHER kind it satisfies a rule that was already
            // holding his hands when it was conjured (the hold, or the asking
            // before it, is this rule AND this kind) -- that order is not a new
            // want, until the bound weapon has served its own kind once
            // (cast/BoundKeep.h: the hold outlives such laps and every IAUS
            // posture has one rank). Any other rule truly wants the other kind:
            // it picks below and letBoundGo takes the bound weapon off first.
            auto* const bw = BoundWeaponInHand(a_follower);
            if (bw) {
                BoundKeep::Ask holdAsk;
                {
                    std::scoped_lock lk(g_forcedMx);
                    if (auto h = g_forcedWeapon.find(a_follower->GetFormID()); h != g_forcedWeapon.end()) {
                        auto* held = h->second.right ? h->second.right : h->second.left;
                        auto* hw = held ? held->As<RE::TESObjectWEAP>() : nullptr;
                        holdAsk = { h->second.rule, hw && (hw->IsBow() || hw->IsCrossbow()) };
                    }
                }
                if (BoundKeep::Keeps(g_boundServed[a_follower->GetFormID()], bw->GetFormID(),
                                     (bw->IsBow() || bw->IsCrossbow()) == a_ranged, asking, holdAsk, lastAsk))
                    return { Result::NoOp, "a bound weapon is in hand", true };
            }
            // LETTING IT GO (review F2 of 14b638f4). While its effect lives the bound weapon is the declared one (rule 1b) and nothing
            // else is let into its hands, so the pick alone would change nothing. The unequip ENDS THE EFFECT, by the engine's own hand:
            // AIProcess's equipped-object setter (1.6.1170 0x70DC00) raises ActorInventoryEvent kWeaponChanged for the hand (for both
            // hands when a two-hander or bow leaves the right), BoundItemEffect::ProcessEvent (0x5B4A90; 1.5.97 0x545900) answers by
            // dispelling its own spell. Unequips are not seated by Harbinger. NoteBoundLetGo: not declared again meanwhile.
            const auto letBoundGo = [&] {
                if (!bw) return;
                const bool leftOnly = heldRight != bw;
                EngineOps::Unequip(a_follower, bw, 1, leftOnly ? Loadout::LeftHandSlot() : nullptr, true, true);
                Logistics::NoteBoundLetGo(a_follower->GetFormID(), bw->GetFormID());
                g_boundServed.erase(a_follower->GetFormID());
                spdlog::info("[equip] {:08X}: letting the bound '{}' go -- a {} weapon is wanted now", a_follower->GetFormID(),
                             bw->GetName() ? bw->GetName() : "?", a_ranged ? "ranged" : "melee");
            };
            if (rightSatisfies || leftSatisfies) {
                // ── OFF-HAND TOP-UP on the satisfied lap (2026-09-13) ─────────
                // Melee, style control ON, a one-hander in the RIGHT hand, no
                // WEAPON in the left. Cheap reads first; the inventory walk only
                // inside the retry cadence and with no cast holding the left.
                // Every early-out is the SAME transparent NoOp as before.
                if (!a_ranged && Config::g_weaponStyleControl.load()) {
                    auto* rightW = heldRight ? heldRight->As<RE::TESObjectWEAP>() : nullptr;
                    auto* leftW  = heldLeft  ? heldLeft->As<RE::TESObjectWEAP>()  : nullptr;
                    auto* leftA  = heldLeft  ? heldLeft->As<RE::TESObjectARMO>()  : nullptr;
                    const auto id  = a_follower->GetFormID();
                    const auto now = std::chrono::steady_clock::now();
                    auto retry = g_offHandRetryAt.find(id);
                    const bool due = retry == g_offHandRetryAt.end() || now >= retry->second;
                    // !OwesLeft (Fable F-A on 1ac3c6b): a heal that displaced the
                    // AI's own shield/off-hand booked a LEFT debt; a force-hold
                    // placed over that unpaid debt can never be settled by the AI
                    // (locked) and Prepare's debt gate then Debounces every later
                    // cast until combat end. The repay (hit / combat end) clears
                    // the debt, then the top-up may fill the hand.
                    if (rightW && IsOneHandMelee(rightW) && !leftW && due &&
                        !LeftReservedForCast(a_follower, g_firingRule) && !Loadout::OwesLeft(id)) {
                        g_offHandRetryAt[id] = now + kOffHandRetry;
                        const Logistics::CombatWeaponStyle roles = WeaponRolesFor(a_follower);
                        // TRANSPARENT either way (Fable F5 on f771399): a refill is a
                        // side effect of a SATISFIED rule, not this tick's action. A
                        // Fired here armed the Scheduler's suppression window (rules
                        // below the equip -- heals -- starved ~1.5 s per refill),
                        // stamped lastFired and fed ProgAllocator::NoteCombatFire.
                        // g_offHandRetryAt is stamped ABOVE, before the attempt, on
                        // purpose: it is the FLOOR on how often the inventory walk
                        // runs (principle 9), not a record of success -- a refused
                        // hold retries in kOffHandRetry, and the only success-state
                        // is the ledger .left EquipLeftHeld writes itself.
                        // APMF EQUIP AUTHORITY (feat/mfo-equip-authority, ABI v8): with
                        // the claim live the ledger is written (RecordLeftHold) and
                        // the set is DECLARED with the off-hand as kEquipSlot_Left;
                        // APMF places it. Send-on-change (F3): the new .left IS the
                        // change. The shield branch is always direct (v9). The
                        // readback (two hops) is the probe's proof of the hand.
                        // Claim-or-keep here as well as in the OOC service, so a
                        // follower first seen IN combat (a load mid-fight) is
                        // claimed on his first equip lap, not at combat end.
                        // NO DECLINE-FALLBACK (marth 2026-09-28, "MFO's fallback is
                        // deprecated"): supported = the declaration is the only road. A
                        // REFUSED claim (the equip seat not installed, or refused while
                        // installed -- RefreshEquipDeclaration logs which) means MFO stays
                        // out: no top-up at all, direct or declared, shield included. The
                        // direct equips are for a wholly ABSENT authority only.
                        const bool authority = APMFBridge::EquipAuthoritySupported();
                        const bool claimed   = authority && APMFBridge::ClaimEquipAuthority(id);
                        if (authority && !claimed) {
                            // MFO stays out (the refusal is logged by RefreshEquipDeclaration).
                        } else if (roles.offHand == 2) {
                            if (auto* w = PickOffHandWeapon(a_follower, roles, daggerMelee, rightW)) {
                                const char* whyNot = nullptr;
                                bool held = false;
                                if (authority) {
                                    RecordLeftHold(a_follower, w);
                                    DeclareFromLedger(a_follower, "off-hand top-up");
                                    LogLeftHandReadback(id);
                                    held = true;
                                } else {
                                    held = EquipLeftHeld(a_follower, w, &whyNot);
                                }
                                if (held) {
                                    EngineOps::DrawHands(a_follower, true);
                                    spdlog::info("[equip] {:08X}: GAMBIT equip off-hand '{}' (dual wield by "
                                                 "perks, top-up{})", id, w->GetFullName() ? w->GetFullName() : "?",
                                                 authority ? ", declared" : "");
                                } else {
                                    spdlog::info("[equip] {:08X}: off-hand '{}' NOT held ({} null, top-up)",
                                                 id, w->GetFullName() ? w->GetFullName() : "?",
                                                 whyNot ? whyNot : "?");
                                }
                            }
                        } else if (roles.offHand == 1 && !(leftA && leftA->IsShield())) {
                            if (auto* sh = PickShield(a_follower)) {
                                EquipShieldOnMain(id, sh->GetFormID(), "shield by perks, top-up");   // v9: Shield is never owned -- always direct
                                if (WeighingEquips()) DeclareFromLedger(a_follower, "shield top-up placement");   // W1: Harbinger places it
                            }
                        }
                    }
                }
                // RANK STAMP (review round 2, marth's ruling): a satisfied lap is this
                // rule holding the hand this lap, so the hold (including one the
                // top-up above just created) carries its rule index.
                {
                    std::scoped_lock lk(g_forcedMx);
                    if (auto h = g_forcedWeapon.find(a_follower->GetFormID()); h != g_forcedWeapon.end())
                        h->second.rule = g_firingRule;
                    if (auto s = g_shieldRank.find(a_follower->GetFormID()); s != g_shieldRank.end())
                        s->second.rule = g_firingRule;   // MFO-B186: the top-up shield is held this lap too
                }
                return { Result::NoOp, "already holding that category", true };
            }
            // THE PICK: WeaponScore inside the ordered class (banner above). RANGED
            // (marth 2026-09-14, 2026-10-01): RangedPickScore = the perk-biased WeaponScore plus
            // an AMMO tier -- a bow/crossbow/gun with no matching ammo carried sorts below every
            // one that has some, and when none has any the perk-biased order stands (the old
            // behaviour with no preferred kind: plain damage). The ammo family is matched from the
            // weapon's own record (Logistics::RangedUsesBolts), the same test ComputeWeaponRoles
            // used to set wantCrossbow, so loot/buy chase the ammo of THIS pick.
            const Logistics::CombatWeaponStyle roles = WeaponRolesFor(a_follower);
            const Logistics::CombatAmmo ammoOwned = a_ranged ? Logistics::CombatAmmoOwned(a_follower)
                                                            : Logistics::CombatAmmo{};
            // LOTD (field 2026-09-26): a museum relic competes only in its own pool,
            // used when NOTHING else of the category is carried.
            RE::TESObjectWEAP* best = nullptr; float bestScore = 0.0f;
            RE::TESObjectWEAP* bestRelic = nullptr; float bestRelicScore = 0.0f;
            for (auto& [obj, data] : InvSnap::Items(a_follower)) {
                if (!obj || data.first <= 0) continue;
                auto* w = obj->As<RE::TESObjectWEAP>();
                if (!eligible(w)) continue;   // staff / non-playable / category / mage daggers (above)
                // KEEP BUT NEVER WIELD (marth 2026-10-19, MFO-B308): a catalog-excluded, non-creature, non-quest
                // weapon (an artifact) is never the pick, bLootSpecialItems or not. Gated HERE, at the source, so
                // the declaration never names it and Harbinger's per-item deny (ABI >= 33) always covers it.
                if (Logistics::NeverWieldWeaponFor(a_follower, w, data.second.get())) continue;
                // `>=` on the float score orders EXACTLY as the old `>=` on the
                // uint16 damage did when no kind is preferred (last equal wins).
                const float score = a_ranged ? Logistics::CombatRangedScore(roles, w, ammoOwned)
                                             : Logistics::CombatWeaponScore(roles, w);
                if (IsMuseumRelic(a_follower, w)) {
                    if (score >= bestRelicScore) { bestRelicScore = score; bestRelic = w; }
                    continue;
                }
                if (score >= bestScore) { bestScore = score; best = w; }
            }
            if (!best && bestRelic) {
                best = bestRelic;
                spdlog::info("[equip] {:08X}: only a museum relic ('{}') is carried for this category -- "
                             "using it until the deposit", a_follower->GetFormID(),
                             bestRelic->GetFullName() ? bestRelic->GetFullName() : "?");
            }
            if (!best) return { Result::FailedSkill, a_ranged ? "no ranged weapon carried"
                                                              : "no melee weapon carried",
                                true };   // transparent -- cannot act, rules below run (§2)
            // GAMBIT ORDER ON THE LEFT HAND (review round 2, marth 2026-09-30: "Gambit
            // order wins ... a poorly ordered gambit board shouldn't be rescued
            // programmatically"). A two-hander / bow takes the left hand too. While a
            // live heal claim ranked ABOVE this equip rule has its cast pending there
            // (HealClaimTakesLeftFrom: rank + ComposedCast::HealTakesLeft), the equip
            // holds off -- transparent, nothing touched -- and puts the weapon back on
            // the first lap after the heal fires or the claim ends. A heal ranked
            // BELOW this rule never claims the hand at all (CastOn's LeftHoldRule gate).
            if (TakesBothHands(best) && HealClaimTakesLeftFrom(a_follower, g_firingRule)) {
                const auto now = std::chrono::steady_clock::now();
                auto& last = g_heldOffLog[a_follower->GetFormID()];
                if (now - last >= std::chrono::seconds(5)) {
                    last = now;
                    spdlog::info("[equip] {:08X}: GAMBIT equip {} '{}' HELD OFF -- it takes both hands and a "
                                 "heal claim ranked above rule {} holds the left hand until its heal fires",
                                 a_follower->GetFormID(), a_ranged ? "ranged" : "melee",
                                 best->GetName() ? best->GetName() : "?", g_firingRule);
                }
                return { Result::NoOp, "held off: a higher-ranked heal claim holds the left hand", true };
            }
            // THE RIGHT HAND'S HEAL (feat/mfo-perhand-heal, review F3 on 9895a53): a live heal claim
            // on the right that OUTRANKS this equip rule keeps the hand, by the same carried rank
            // the left uses (no tenure). A higher-ranked equip rule takes it, and the heal road
            // releases the right heal on its next lap (a weapon now owns the right hand).
            if (const int healRule = RightHealRule(a_follower->GetFormID()); healRule < g_firingRule) {
                const auto now = std::chrono::steady_clock::now();
                // Its own throttle key (review round 2, SEV-5): not shared with the left's line.
                static std::unordered_map<RE::FormID, std::chrono::steady_clock::time_point> s_rightHeldOffLog;
                auto& last = s_rightHeldOffLog[a_follower->GetFormID()];
                if (now - last >= std::chrono::seconds(5)) {
                    last = now;
                    spdlog::info("[equip] {:08X}: GAMBIT equip {} '{}' HELD OFF -- a heal claim (rule {}) ranked "
                                 "above rule {} holds the right hand for a second heal recipient",
                                 a_follower->GetFormID(), a_ranged ? "ranged" : "melee",
                                 best->GetName() ? best->GetName() : "?", healRule, g_firingRule);
                }
                return { Result::NoOp, "held off: a higher-ranked heal claim holds the right hand", true };
            }
            const std::uint16_t bestDmg = best->GetAttackDamage();
            // Off-hand plan (one-hander in the right; offHand 2 -> a second one-
            // hander, 1 -> a shield), gated on bWeaponStyleControl. A live cast
            // claim/lock on the left WINS: nothing goes there while one stands.
            RE::TESObjectWEAP* offHandW  = nullptr;
            RE::TESObjectARMO* offHandSh = nullptr;
            bool               offHandHeld   = false;     // EquipLeftHeld's verdict for offHandW
            const char*        offHandWhyNot = nullptr;   // ... and its reason when false
            bool               authority     = false;     // APMF equip authority live for this follower (set below)
            const bool offHandWanted = !a_ranged && roles.offHand != 0 && IsOneHandMelee(best) &&
                                       Config::g_weaponStyleControl.load();
            const bool leftCastHeld  = offHandWanted && LeftReservedForCast(a_follower, g_firingRule);
            if (offHandWanted && !leftCastHeld) {
                // The WEAPON hold (a prevent-removal lock) is also refused over an
                // open LEFT gear debt (F-A, same reason as the top-up); the shield
                // is a plain equip the AI can take back, so no gate.
                if (roles.offHand == 2) {
                    if (!Loadout::OwesLeft(a_follower->GetFormID()))
                        offHandW = PickOffHandWeapon(a_follower, roles, daggerMelee, best);
                } else {
                    offHandSh = PickShield(a_follower);
                }
            }
            if (auto* mgr = RE::ActorEquipManager::GetSingleton()) {
                if (Config::g_weaponStyleControl.load()) {
                    // T#76 FORCE-HOLD. forceEquip=true (7th arg, after extraData,
                    // count, slot, queueEquip) sets the engine's prevent-removal
                    // lock so the follower's OWN combat AI cannot auto-unequip the
                    // weapon to re-arm a spell -- the both-hands caster thrash
                    // v1.0.62 narrowed but did not close. The both-hands "already
                    // holding that category" NoOp above then keeps the rule
                    // satisfied with no re-equip until the gambit's condition goes
                    // false, when the scheduler releases it (ReconcileForcedWeapon).
                    const auto id = a_follower->GetFormID();
                    // A DIFFERENT weapon may still be locked from before -- a
                    // category flip (melee<->ranged), OR a base-mage daggers-only
                    // SAME-category swap (a looted sword was force-locked, then
                    // holdsCategory rejected it and the loop picked a dagger; the
                    // satisfied NoOp no longer catches this melee->melee case since
                    // c97035f). Force-unequip the old lock first, then lock the new.
                    // Read/write the map UNDER the lock; do the engine calls
                    // OUTSIDE it (SEV-1 discipline). The LEFT hold (2026-09-13)
                    // follows the same rule, released FIRST: a bow or two-hander
                    // needs that hand free and a prevent-removal lock refuses it.
                    RE::TESBoundObject* oldForced = nullptr;
                    RE::TESBoundObject* oldLeft   = nullptr;
                    {
                        std::scoped_lock lk(g_forcedMx);
                        if (auto old = g_forcedWeapon.find(id); old != g_forcedWeapon.end()) {
                            if (old->second.right && old->second.right != best) oldForced = old->second.right;
                            if (old->second.left  && old->second.left != offHandW) oldLeft = old->second.left;
                        }
                    }
                    // APMF EQUIP AUTHORITY (feat/mfo-equip-authority, ABI v8): with
                    // the standing claim live MFO makes NO equip call. The old
                    // holds are still force-UNEQUIPPED (they may carry MFO's own
                    // prevent-removal lock from a legacy-path hold, which APMF's
                    // non-forced equip could not displace; unequips are never
                    // seated), the ledger is written exactly as below, and the
                    // set is DECLARED from it with .right as kEquipSlot_Right and
                    // .left as kEquipSlot_Left -- APMF's pass places each in its
                    // hand. The shield is always direct (v9: never owned). Without the authority:
                    // byte-identical to before (right force-equipped here,
                    // EquipLeftHeld below).
                    // NO DECLINE-FALLBACK (marth 2026-09-28): a REFUSED claim does not
                    // re-enable the direct equip below; only an ABSENT authority does.
                    authority = APMFBridge::EquipAuthoritySupported();
                    const bool claimed = authority && APMFBridge::ClaimEquipAuthority(id);
                    // NEVER UNEQUIP WHAT CANNOT BE REPLACED (review F2 on f2c8e2b): with the
                    // authority supported but the claim REFUSED, no declaration will put the
                    // new pick on, so the old holds are left in his hands (the refusal is
                    // logged by RefreshEquipDeclaration).
                    const bool canReplace = !authority || claimed;
                    if (!canReplace)   // MFO stays out: no unequip, no ledger, no direct equip
                        return { Result::NoOp, "equip authority refused (MFO leaves the hands to the engine)", true };
                    if (oldLeft && canReplace)   // the LEFT slot, as every left-hand unequip (F4 parity)
                        EngineOps::Unequip(a_follower, oldLeft, 1, Loadout::LeftHandSlot(), true, true);
                    if (oldForced && canReplace)
                        EngineOps::Unequip(a_follower, oldForced, 1, nullptr, true, true);
                    letBoundGo();
                    if (!authority)
                        EngineOps::Equip(a_follower, best, 1, nullptr, true, true);
                    {
                        std::scoped_lock lk(g_forcedMx);
                        const bool fresh = g_forcedWeapon.find(id) == g_forcedWeapon.end();
                        auto& hold = g_forcedWeapon[id];
                        if (fresh) {   // what his hands held before this hold (StandDownCasterHands puts it back)
                            const auto gear = [&](bool a_left) -> RE::FormID {
                                auto* o = a_follower->GetEquippedObject(a_left);
                                return o && (o->As<RE::TESObjectWEAP>() || o->As<RE::TESObjectARMO>()) && o != best && o != bw ? o->GetFormID() : 0;
                            };
                            hold.prevRight = gear(false);
                            hold.prevLeft  = gear(true);
                        }
                        hold.right = best;
                        hold.forcedRight = !authority;   // runtime only: the legacy force-equip above
                        hold.rule  = g_firingRule;   // RANK STAMP (review round 2)
                        if (oldLeft) { hold.left = nullptr; hold.forcedLeft = false; }
                    }
                    // Off-hand (style control ON only -- see the plan above). The
                    // hold's OUTCOME feeds the `[equip]` line below: it says
                    // "+ off-hand" only for a hold that actually happened.
                    if (offHandW) {
                        if (authority) { RecordLeftHold(a_follower, offHandW); offHandHeld = true; }
                        else           offHandHeld = EquipLeftHeld(a_follower, offHandW, &offHandWhyNot);   // force-held, ledger .left
                    } else if (offHandSh) {
                        EquipShieldOnMain(id, offHandSh->GetFormID());   // plain (F3: main thread); v9: Shield is never owned, always direct
                    }
                    if (authority) {
                        DeclareFromLedger(a_follower, a_ranged ? "gambit equip ranged" : "gambit equip melee");
                        if (offHandHeld) LogLeftHandReadback(id);   // criterion 7: the hand reached the engine
                    }
                } else if (WeighingEquips()) {
                    // W1: kill switch off = one plain equip, no ledger, no preference. Harbinger places it (ch.17).
                    if (APMFBridge::ClaimEquipAuthority(a_follower->GetFormID())) letBoundGo();   // refused = nothing could replace it
                    WantPlacement(a_follower->GetFormID(), best->GetFormID(), PlacementSlotFor(best, false),
                                  "gambit equip, bWeaponStyleControl off");
                    DeclareFromLedger(a_follower, "gambit equip placement");
                } else {
                    EngineOps::Equip(a_follower, best);   // kill-switch off: today's behaviour exactly
                }
            }
            // FLAIR #4: visibly COMMIT to the new tool -- steel out, squared up
            // -- rather than leaving the swap in whatever draw state the last
            // weapon had. The exact call Loadout.cpp:240 already ships for the
            // cast path; drawing while already drawn is a no-op, and this path
            // only runs on a real equip Fired (which buys a suppression window),
            // so it cannot repeat-fire.
            EngineOps::DrawHands(a_follower, true);
            const auto nm = [](RE::TESBoundObject* o) { return o && o->GetName() ? o->GetName() : "?"; };
            spdlog::info("[equip] {:08X}: GAMBIT equip {} '{}' dmg={}{}{}{}{}", a_follower->GetFormID(),
                         a_ranged ? "ranged" : "melee", nm(best), bestDmg,
                         Logistics::CombatWeaponScore(roles, best) != static_cast<float>(bestDmg) ? " (perk-preferred kind)" : "",
                         offHandW  ? (offHandHeld
                                        ? std::format(" + off-hand '{}' (dual wield by perks)", nm(offHandW))
                                        : std::format(" off-hand '{}' NOT held ({} null)", nm(offHandW),
                                                      offHandWhyNot ? offHandWhyNot : "?"))
                         : offHandSh ? std::format(" + shield '{}' (shield by perks)", nm(offHandSh)) : std::string{},
                         leftCastHeld ? " (off-hand skipped: a cast holds the left hand)" : "",
                         authority ? " [declared: APMF equip authority]" : "");
            return { Result::Fired, a_ranged ? "equipped ranged" : "equipped melee" };
        }

        // (EquipTorch moved to Logistics -- torch is upkeep, not a combat action, #35.)

    // ── T#76: EQUIP FORCE-HOLD lifecycle ──────────────────────────────────────
    namespace {
        // READBACK (Fable F4 on f771399, principle 5 -- observe the path, do not
        // assume it): after a left-hand hold is released or yielded, log what the
        // LEFT hand holds. What is KNOWN: the unequip is QUEUED (a_queueEquip=true)
        // on the follower's own AI process and drains in the follower's update; a
        // read on this same call would only ever show the weapon still there.
        // What is NOT established (Fable F-C on 1ac3c6b): the in-frame order of
        // that drain against MainThread's queue, which drains inside the PLAYER's
        // Update vfunc -- a single Post could run BEFORE the follower's update of
        // the same frame and read stale. So the read is posted TWICE (a posted fn
        // may Post again; the repost lands NEXT frame, MainThread.h) -- one full
        // frame boundary after the drain, whatever the two updates' order within
        // a frame. Readings: a spell = conclusive (the slot-named unequip cleared
        // the lock); none = informative; the weapon = the lock survived -- with
        // the double Post no longer confusable with a stale read. VR (no pump)
        // reads inline and is then only an honest "queued, not yet applied".
        void LogLeftHandReadback(RE::FormID a_id) {
            auto read = [a_id]() {
                auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_id);
                if (!actor) return;
                auto* held = actor->GetEquippedObject(true);
                spdlog::info("[hold] {:08X}: left readback = {}", a_id,
                             held ? (held->GetName() && *held->GetName() ? held->GetName() : "?")
                                  : "none");
            };
            if (MainThread::IsInstalled()) MainThread::Post([read]() { MainThread::Post(read); });
            else                           read();
        }
    }

    std::pair<RE::FormID, RE::FormID> ForcedHoldFor(RE::FormID a_follower) {
        std::scoped_lock lk(g_forcedMx);
        const auto it = g_forcedWeapon.find(a_follower);
        if (it == g_forcedWeapon.end()) return { 0, 0 };
        return { it->second.right ? it->second.right->GetFormID() : 0u,
                 it->second.left  ? it->second.left->GetFormID()  : 0u };
    }

    RE::FormID ShieldTopUpFor(RE::FormID a_follower) {
        std::scoped_lock lk(g_forcedMx);
        const auto it = g_shieldRank.find(a_follower);
        return it == g_shieldRank.end() ? 0u : it->second.shield;
    }

    void StandDownCasterHands(RE::Actor* a_follower) {
        if (!a_follower || a_follower->IsDead()) return;
        const auto id = a_follower->GetFormID();
        ForcedHold hold;
        {
            std::scoped_lock lk(g_forcedMx);
            const auto it = g_forcedWeapon.find(id);
            if (it == g_forcedWeapon.end()) return;
            // NON-WEIGHING ROAD (bWeighWeapons 0, the default; review finding 1): ReleaseForcedWeapon unequips the hold's hands and re-arms them
            // NON-forced two hops later, which would put the very dagger back. Mark the hold so that re-arm puts back the pre-fight hands
            // (prevRight / prevLeft) instead, and skips a weapon that was not his.
            if (!WeighingEquips()) { it->second.casterStandDown = true; return; }
            hold = it->second;
        }
        if (hold.forcedLeft || hold.forcedRight) return;   // a legacy lock: ReleaseForcedWeapon clears and re-arms it
        auto* mgr = RE::ActorEquipManager::GetSingleton();
        if (!mgr) return;
        const auto nm = [](RE::TESBoundObject* o) { return o && o->GetName() ? o->GetName() : "?"; };
        // Queued, non-placed unequips (never seated): the same calls ReleaseForcedWeapon makes. The AI's spells come back on their own.
        if (hold.right && a_follower->GetEquippedObject(false) == hold.right && hold.right->GetFormID() != hold.prevRight) {
            EngineOps::Unequip(a_follower, hold.right, 1, nullptr, true, true);
            spdlog::info("[equip] {:08X}: caster stand-down -- '{}' taken out of the right hand (the fight is over; his hands go back to spells)",
                         id, nm(hold.right));
        }
        if (hold.left && a_follower->GetEquippedObject(true) == hold.left && hold.left->GetFormID() != hold.prevLeft) {
            EngineOps::Unequip(a_follower, hold.left, 1, Loadout::LeftHandSlot(), true, true);
            spdlog::info("[equip] {:08X}: caster stand-down -- '{}' taken out of the left hand", id, nm(hold.left));
        }
        for (const bool left : { false, true }) {
            const RE::FormID prev = left ? hold.prevLeft : hold.prevRight;
            if (prev == 0) continue;
            auto* form = RE::TESForm::LookupByID(prev);
            auto* obj  = form ? form->As<RE::TESBoundObject>() : nullptr;
            if (!obj) continue;
            const auto inv = InvSnap::Items(a_follower);
            const auto it  = inv.find(obj);
            if (it == inv.end() || it->second.first <= 0) continue;   // sold / handed away since
            WantPlacement(id, prev, PlacementSlotFor(obj, left), "caster stand-down: pre-fight hand");
            spdlog::info("[equip] {:08X}: caster stand-down -- pre-fight {} hand '{}' asked back (ch.17 placement)", id,
                         left ? "left" : "right", nm(obj));
        }
    }

    void ReleaseForcedWeapon(RE::Actor* a_follower, bool a_standDown, bool a_leaving) {
        if (!a_follower) return;
        const auto id = a_follower->GetFormID();
        ForgetEquipAsk(id);   // released (dismissal, combat end, rule false): that rule no longer stands
        ForcedHold hold;
        bool hadHold = false;
        {
            std::scoped_lock lk(g_forcedMx);
            g_shieldRank.erase(id);   // MFO-B186: the equip rule's hold is over, its shield rank with it
            auto it = g_forcedWeapon.find(id);
            if (it != g_forcedWeapon.end()) {
                hold = it->second;
                g_forcedWeapon.erase(it);
                hadHold = true;
            }
        }
        // SILVER (ClickUp 86e3p2gp9): every release closes the silver episode; when the hold's
        // right hand was the silver gambit's weapon, the MAIN weapon it replaced is what goes back
        // on below (never the silver one, never nothing). Outside g_forcedMx (its own lock).
        const RE::FormID silverMain = SilverHoldEnded(id, hold.right);
        if (!hadHold) return;
        g_offHandRetryAt.erase(id);   // next combat's off-hand top-up starts fresh
        g_leftHeldRefusal.erase(id);  // ... and a refused hold is reported afresh
        // ── WEIGHTING W1 (marth 2026-10-12, "Direct equip is going. Harbinger has all the responsibility
        // now."). Under Harbinger ABI >= 22 MFO never placed a prevent-removal lock (the hold was placed by
        // Harbinger's ch.17 equip pass, non-forced), so there is NO lock to clear: no force-unequip and no
        // re-arm. The weapons stay in his hands, the ch.26 preference is withdrawn (the ledger is empty now)
        // and the hands are unowned on the next declaration, so his AI owns them again exactly as after
        // today's unequip + non-forced re-arm. A released SILVER hold's main weapon goes back as a ch.17
        // placement (never a direct equip). The stand-down sheathe stays (not an equip).
        if (WeighingEquips()) {
            // A hand MFO itself FORCE-equipped (the legacy road, e.g. placed while bApmfEquipAuthority was off and
            // released after it was toggled back on) still carries the prevent-removal lock: that hand keeps the
            // force-UNEQUIP (review of e06a54f, SEV-3), and on a stand-down its weapon is asked back as a ch.17
            // placement (never a direct re-equip). Engine calls outside g_forcedMx (the SEV-1 discipline).
            if (hold.forcedLeft || hold.forcedRight) {
                UnequipLockedHands(a_follower, hold.forcedLeft ? hold.left : nullptr, hold.forcedRight ? hold.right : nullptr);   // F1: pair kept in FWPN until it ran
                spdlog::info("[equip] {:08X}: legacy force-hold lock cleared on release ({}{})", id,
                             hold.forcedRight ? "right" : "", hold.forcedLeft ? (hold.forcedRight ? "+left" : "left") : "");
                if (a_standDown && !a_leaving && !a_follower->IsDead()) {
                    if (hold.forcedLeft && hold.left)
                        WantPlacement(id, hold.left->GetFormID(), PlacementSlotFor(hold.left, true), "stand-down re-arm (legacy lock cleared)");
                    if (hold.forcedRight && hold.right && silverMain == 0)
                        WantPlacement(id, hold.right->GetFormID(), PlacementSlotFor(hold.right, false), "stand-down re-arm (legacy lock cleared)");
                }
            }
            if (silverMain != 0 && !a_follower->IsDead()) {
                if (a_leaving) {
                    // LEAVING (dismissal / MFO off): ch.17 is already released and ForgetPlacements is about to
                    // run, so a placement would be erased and he would leave holding the silver weapon. The
                    // documented exception (as Loadout::Restore): the legacy direct NON-forced re-arm, two
                    // main-thread hops (#62; the silver unequip of a legacy lock above is queued).
                    if (MainThread::IsInstalled()) {
                        const RE::FormID mainId = silverMain;
                        auto reArm = [id, mainId]() {
                            auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
                            auto* mgr   = RE::ActorEquipManager::GetSingleton();
                            auto* obj   = RE::TESForm::LookupByID<RE::TESBoundObject>(mainId);
                            if (!actor || !mgr || !obj || actor->IsDead() || actor->IsDisabled()) return;
                            const auto inv = InvSnap::Items(actor);
                            const auto it = inv.find(obj);
                            if (it == inv.end() || it->second.first <= 0) return;
                            EngineOps::Equip(actor, obj, 1, nullptr, true, false);   // forceEquip = FALSE
                            spdlog::info("[equip] {:08X}: leaving MFO -- main weapon '{}' re-armed in place of the "
                                         "silver one (direct, non-forced: ch.17 is already released)", id,
                                         obj->GetName() ? obj->GetName() : "?");
                        };
                        MainThread::Post([reArm]() { MainThread::Post(reArm); });
                    }
                } else {
                    auto* mainForm = RE::TESForm::LookupByID(silverMain);
                    WantPlacement(id, silverMain, PlacementSlotFor(mainForm, false), "silver hold released: main weapon back");
                }
            }
            RefreshPreference(a_follower, "force-hold released");
            if (a_standDown && MainThread::IsInstalled()) {
                MainThread::Post([id]() {
                    auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
                    if (actor && !actor->IsDead() && !actor->IsDisabled() && !actor->IsInCombat())
                        EngineOps::DrawHands(actor, false);
                });
            }
            APMFBridge::ReleaseEquipment(id);   // ch.15, the single release choke point (below, unchanged)
            spdlog::info("[equip] {:08X}: force-hold released{} -- no unequip / re-arm of what Harbinger placed (weighting: placed "
                         "it non-forced; the AI owns the hands again{})", id, hold.left ? " (both hands)" : "",
                         !silverMain ? "" : a_leaving ? ", main weapon re-arm requested in place of the silver one"
                                                      : ", main weapon placement asked in place of the silver one");
            return;
        }
        // forceEquip=true on the UNequip. CORRECTED 2026-09-22 (disassembly, Fable
        // spot check): the reason that stood here for months was WRONG, and a
        // rules-shaped comment that teaches a false fact is worse than none.
        //   * WRONG: "a plain unequip would be REFUSED against a forced item and
        //     the follower would stay stuck holding the weapon". `UnequipObject`
        //     does not work that way. Its dispatcher (AE `0x6CB550`, at
        //     `0x6CB5DA`) clears `ExtraCannotWear` UNCONDITIONALLY with a constant
        //     zero, BEFORE it even reads the force byte -- so a plain unequip
        //     releases the lock exactly as a forced one does, and "stuck holding
        //     it forever" was never a reachable state on this path.
        //   * The only non-forced refusal anywhere near here is on the EQUIP side
        //     (`0x69FB2A`): an equip with `!forceEquip` is refused when the
        //     CALLER-SUPPLIED extraData carries kCannotWear. MFO passes `nullptr`,
        //     so that gate never even applies to us.
        // The force flag STAYS: it is harmless, it is what every other release
        // path in this file passes (one shape, not two), and it keeps the call
        // correct if the dispatcher's unconditional clear is ever version-specific.
        // What it is NOT is load-bearing against a freeze. The lock itself is
        // `ExtraCannotWear` (extra type `0x3D`) on the WORN item's ExtraDataList --
        // see Docs/ENGINE_NOTES.md for where it is written and why the queued path
        // cannot set it either.
        // Engine calls OUTSIDE the lock. BOTH hands (2026-09-13): the
        // dual-wield left hold is released by the same call, same flags.
        // The LEFT hold names its slot (F4), mirroring EquipLeftHeld; the right
        // keeps the slot-less call it has always had.
        UnequipLockedHands(a_follower, hold.left, hold.right);   // F1: the pair stays in FWPN until the posted unequip ran
        // ── STAND DOWN = SHEATHE, NOT UNEQUIP (marth 2026-09-22) ─────────────────
        // The force-unequip above stays exactly as it was -- it is the only way to
        // clear the prevent-removal lock, and a follower left locked to a weapon can
        // never cast again. What it also does is take the weapon OFF THE BODY, so the
        // follower stands there empty-handed until something re-arms him: the field saw
        // Cicero's weapons "vanishing and returning" three times in one dragon fight,
        // and at a real combat end nothing re-arms until the NEXT fight.
        //
        // So on a stand-down the SAME weapon(s) go straight back on, NON-FORCED (no
        // lock, so the AI owns them again and may swap them whenever it likes), and the
        // follower is sheathed. Nothing else changes: the ledger is already erased, the
        // ch.15 claim is released below, and with no hold the ch.17 declaration leaves
        // both hands UNOWNED (RefreshEquipDeclaration rule 1), so APMF's seat refuses
        // none of this.
        //
        // TWO MAIN-THREAD HOPS, deliberately. The unequip above is a QUEUED engine op
        // (a_queueEquip = true) and re-equipping the same object in the same breath
        // would race it, so this rides the SAME double-post idiom LogLeftHandReadback
        // in this file already uses to observe a settled hold -- roughly two frames,
        // far below anything a player can see. It is also the #62 rule: an equip
        // rebuilds biped 3D and belongs on the main thread, never on this job worker.
        // Re-resolved on the frame that runs (the captured pointers may be stale by
        // then), skipped for a dead/disabled follower, skipped for an item the follower
        // no longer owns (sold/handed back between the hops), and skipped for a hand
        // something has ALREADY put a weapon into -- it re-arms, it never evicts.
        // SILVER (ClickUp 86e3p2gp9): a released silver hold re-arms the MAIN weapon it replaced in
        // its place, on EVERY release (the silver weapon is never what comes back, and the follower
        // is never left without his main weapon); the left hand only on a stand-down, as before,
        // and the sheathe only on a stand-down.
        if ((a_standDown || silverMain != 0) && (hold.left || hold.right) && MainThread::IsInstalled()) {
            // CASTER STAND-DOWN (StandDownCasterHands marked it): the hands go back to what he held before the hold (a weapon not his is skipped).
            const RE::FormID rightID = hold.casterStandDown ? hold.prevRight   // checked first: prevRight already excludes the hold's own weapon
                                     : silverMain ? silverMain
                                     : (hold.right ? hold.right->GetFormID() : 0);
            const RE::FormID leftID  = hold.casterStandDown ? hold.prevLeft
                                     : (a_standDown && hold.left) ? hold.left->GetFormID() : 0;
            const bool standDown = a_standDown;
            const bool silverBack = silverMain != 0;
            auto reArm = [id, rightID, leftID, standDown, silverBack]() {
                auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
                auto* mgr   = RE::ActorEquipManager::GetSingleton();
                if (!actor || !mgr || actor->IsDead() || actor->IsDisabled()) return;
                const auto inv = InvSnap::Items(actor);
                const auto owns = [&inv](RE::FormID a_form) -> RE::TESBoundObject* {
                    if (a_form == 0) return nullptr;
                    auto* form = RE::TESForm::LookupByID(a_form);
                    auto* obj  = form ? form->As<RE::TESBoundObject>() : nullptr;
                    if (!obj) return nullptr;
                    const auto it = inv.find(obj);
                    return (it != inv.end() && it->second.first > 0) ? obj : nullptr;
                };
                int put = 0;
                if (auto* r = owns(rightID); r && !actor->GetEquippedObject(false)) {
                    EngineOps::Equip(actor, r, 1, nullptr, true, false);   // forceEquip = FALSE
                    ++put;
                }
                if (auto* l = owns(leftID); l && !actor->GetEquippedObject(true)) {
                    EngineOps::Equip(actor, l, 1, Loadout::LeftHandSlot(), true, false);
                    ++put;
                }
                // SHEATHE: drop the drawn state, leave the weapon equipped. Only out of
                // combat -- a stand-down that raced a fresh fight must not put a drawn
                // weapon away (the engine draws it again anyway, but forcing the graph
                // the other way mid-engagement is not ours to do).
                //
                // A TENSION, STATED RATHER THAN BURIED (`Docs/GAMBIT_FLAIR.md:299`
                // rejected a post-combat sheathe flourish with "sheathing is the
                // vanilla AI's; sending sheath/pose animation events against it is a
                // tug-of-war with the engine"). This is NOT that: it is the engine's
                // own `Actor::DrawWeaponMagicHands(false)` (vfunc 0A6, pinned
                // `include/RE/A/Actor.h:360`, the same call `Loadout.cpp:341/429` and
                // `Probe.cpp:270` already make on a follower), not a graph event, and
                // it is only made OUT OF COMBAT where the vanilla AI wants the weapon
                // sheathed anyway -- so it agrees with the AI instead of contending
                // with it. It is also NOT what delivers marth's ask: the RE-ARM above
                // is (an equipped weapon is drawn on the body, an unequipped one is
                // not). If this one line ever proves to fight the AI, deleting it
                // costs nothing and the fix still stands.
                if (standDown && !actor->IsInCombat()) EngineOps::DrawHands(actor, false);
                if (put)
                    spdlog::info("[equip] {:08X}: {} re-arm -- {} weapon(s) put back NON-forced{}{} (the hold is "
                                 "over; the AI owns them again)", id, standDown ? "stand-down" : "release", put,
                                 silverBack ? ", the main weapon in place of the silver one" : "",
                                 standDown ? " and sheathed" : "");
            };
            MainThread::Post([reArm]() { MainThread::Post(reArm); });
        }
        // APMF ch.15: hands are free again -- release the equipment claim too, so
        // MFO's own EquipGateThunk re-enforces immediately if APMF is absent (no-op
        // if APMF is absent/off or no claim was ever made). This is the single choke
        // point every release path (Reconcile's release branch, Followers.cpp/
        // Scheduler.cpp teardown) funnels through.
        APMFBridge::ReleaseEquipment(id);
        spdlog::info("[equip] {:08X}: force-hold released{}", id,
                     hold.left ? " (both hands)" : "");
        if (hold.left) LogLeftHandReadback(id);
    }

    // ── THE LEFT HAND YIELDS TO A CAST (2026-09-13) ─────────────────────────
    // Drop ONLY the dual-wield left hold (force-unequip clears its prevent-
    // removal lock; ForcedHold::left = null; the right hold stays). Callers:
    // CastOn's commitPreempt the instant a plan takes the left -- BEFORE
    // Prepare's EquipSpell would meet the lock -- and ReconcileForcedWeapon when
    // a claim/lock is seen live on the left (the ComposedCast heal path never
    // passes CastOn). Re-arms the top-up so the hand refills once the cast's
    // lock lapses. A left-ONLY hold (AI-equipped right) erases the entry and
    // releases the APMF equipment claim, so the claim never outlives the hold.
    // Idempotent. Worker-serial; map under the lock, engine call outside it.
    bool YieldForcedLeftHand(RE::Actor* a_follower, const char* a_why, bool a_twoHandToo,
                             RE::TESBoundObject** a_outLeft, RE::TESBoundObject** a_outRight) {
        if (!a_follower) return false;
        const auto id = a_follower->GetFormID();
        RE::TESBoundObject* left    = nullptr;
        RE::TESBoundObject* right2h = nullptr;   // a two-hander / bow right hold (a_twoHandToo)
        bool lastHold = false;
        {
            std::scoped_lock lk(g_forcedMx);
            auto it = g_forcedWeapon.find(id);
            if (it == g_forcedWeapon.end()) return false;
            left = it->second.left;
            if (a_twoHandToo && TakesBothHands(it->second.right)) right2h = it->second.right;
            if (!left && !right2h) return false;
            it->second.left = nullptr;
            it->second.forcedLeft = false;   // the force-unequip below clears its lock
            if (right2h) { it->second.right = nullptr; it->second.forcedRight = false; }
            if (it->second.Empty()) { g_forcedWeapon.erase(it); lastHold = true; }
        }
        if (a_outLeft)  *a_outLeft  = left;
        if (a_outRight) *a_outRight = right2h;
        // A FLOOR, not a reset (F1, principle 9): the top-up may refill the hand
        // no sooner than kOffHandRetry from this yield. Erasing the stamp let a
        // refused cast (yield -> EquipSpell -> refusal -> top-up -> yield...) cycle
        // the left hand weapon<->spell every lap; now it costs one per 5 s at most.
        g_offHandRetryAt[id] = std::chrono::steady_clock::now() + kOffHandRetry;
        // LEFT SLOT on the unequip (F4), mirroring the equip: a slot-less unequip
        // by object is unverified against a one-hander the engine could resolve
        // to the RIGHT hand, which would leave the left prevent-removal lock
        // standing and the hand unable to take a spell (heals are left-only).
        // The two-hander's unequip is ReleaseForcedWeapon's own right-hand call
        // (default slot, forced, which clears its prevent-removal lock).
        UnequipLockedHands(a_follower, left, right2h);   // F1: the pair stays in FWPN until the posted unequip ran
        if (lastHold) APMFBridge::ReleaseEquipment(id);
        // W1 (D3): the hand now carries only the spell -- the ch.26 preference drops its weapon at once.
        // The unequip above stays: it is not an equip, it clears the hand for the cast's own spell
        // placement (Loadout::Prepare, the cast DELIVERY, untouched by the weighting brief).
        RefreshPreference(a_follower, "hand yielded to a cast");
        // D6 (field 2026-12-22): the off-hand top-up can declare a left weapon in the SAME lap a later rule's cast takes that hand.
        // Withdraw it now: the ch.17 declaration is rebuilt from the ledger, which no longer holds it (send-on-change inside).
        if (Logistics::EquipAuthorityLive(id)) DeclareFromLedger(a_follower, "hand yielded to a cast");
        spdlog::info("[equip] {:08X}: {} hold yielded ({}){}", id,
                     right2h ? "two-handed (it takes the left hand too)" : "left-hand", a_why,
                     lastHold ? " -- no hold remains" : "");
        if (left) LogLeftHandReadback(id);
        return true;
    }

    // ── GAMBIT ORDER ON THE LEFT HAND (review round 2; contract in
    // Actuation_internal.h beside the declarations) ──────────────────────────────
    void UnrankForcedHold(RE::FormID a_follower) {
        ForgetEquipAsk(a_follower);   // the old source's rank, as the hold's below (worker)
        std::scoped_lock lk(g_forcedMx);
        if (const auto it = g_forcedWeapon.find(a_follower); it != g_forcedWeapon.end()) it->second.rule = kNoRule;
        if (const auto s = g_shieldRank.find(a_follower); s != g_shieldRank.end()) s->second.rule = kNoRule;
    }

    int LeftHoldRule(RE::FormID a_follower) {
        ShieldRank shield;
        {
            std::scoped_lock lk(g_forcedMx);
            const auto it = g_forcedWeapon.find(a_follower);
            if (it != g_forcedWeapon.end() &&
                (it->second.left || TakesBothHands(it->second.right)))
                return it->second.rule;
            const auto s = g_shieldRank.find(a_follower);
            if (s == g_shieldRank.end()) return kNoRule;
            shield = s->second;   // copied: the engine reads below run outside the lock
        }
        // The shield-by-perks top-up (MFO-B186): held by rank only while that shield
        // is the object in the LEFT hand. NOT erased on a miss: the equip is posted to
        // the main thread, so the first lap after the stamp can still see the old hand.
        // A stale record answers only while its shield is in the hand, and is dropped
        // when the equip rule's hold ends: ReleaseForcedWeapon, or ReconcileForcedWeapon's
        // no-ledger branch (a top-up over the AI's own one-hander has no ledger entry),
        // or a revert.
        auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_follower);
        auto* leftObj = actor ? actor->GetEquippedObject(true) : nullptr;
        return (leftObj && leftObj->GetFormID() == shield.shield) ? shield.rule : kNoRule;
    }

    bool HealClaimTakesLeftFrom(RE::Actor* a_follower, int a_holdRule) {
        const auto fid = a_follower ? a_follower->GetFormID() : 0;
        if (fid == 0) return false;
        const RE::FormID heal = APMFBridge::GetHealCastSpell(fid, APMFBridge::kApmfHandLeft);   // the LEFT hand's heal
        if (heal == 0) {
            // THE STREAM CAP'S RE-STREAM GAP (MFO-B177): no claim stands for one lap,
            // but the heal's LEFT lock keeps its rank until the rule re-claims, and
            // that re-claim is due now (the cast is pending by definition). Same rank
            // test as below; with no kept lock this is the old "no heal claim" answer.
            const int restream = HealRestreamRule(fid);
            return restream != kNoRule && a_holdRule >= restream;
        }
        // The heal's rank is its LEFT lock's owningRule (carried, never inferred).
        // No lock naming it (the OOC Logistics caller, kNoRule) ranks below any
        // real rule, exactly as CanPreemptHand treats an unowned hand.
        int healRule = kNoRule;
        if (auto it = g_castLock.find(fid); it != g_castLock.end() &&
                                            it->second.hand[kHandLeft].spell == heal)
            healRule = it->second.hand[kHandLeft].owningRule;
        if (a_holdRule < healRule) return false;   // the equip gambit outranks: it keeps the hand
        return ComposedCast::HealTakesLeft(a_follower);
    }

    bool LeftReservedForCast(RE::Actor* a_follower, int a_holdRule) {
        if (!CastHandHeld(a_follower, kHandLeft)) return false;
        const auto fid = a_follower->GetFormID();
        // Anything but a lone heal claim on the left (an offense claim, a lock
        // with no heal claim behind it) keeps the answer it always had. A heal lock
        // kept through its stream-cap re-stream gap (MFO-B177) is judged by rank,
        // like the claim it stands for.
        if ((APMFBridge::GetHealCastSpell(fid, APMFBridge::kApmfHandLeft) == 0 && HealRestreamRule(fid) == kNoRule) ||
            APMFBridge::IsOwnedCastActiveOnHand(fid, APMFBridge::kApmfHandLeft))
            return true;
        return HealClaimTakesLeftFrom(a_follower, a_holdRule);
    }

    void ReconcileForcedWeapon(RE::Actor* a_follower, int a_wantStance, bool a_condKnownFalse) {
        if (!a_follower) return;
        if (g_boundServed.contains(a_follower->GetFormID()) && !BoundWeaponInHand(a_follower))
            g_boundServed.erase(a_follower->GetFormID());   // it left his hand: the next conjured one starts unserved
        // No equip rule stands this lap and that is KNOWN: a later asking is a new want (with or without a hold).
        if (a_condKnownFalse && a_wantStance == 0) ForgetEquipAsk(a_follower->GetFormID());
        // BOUND WEAPONS under the APMF equip authority (round 4): this runs every
        // in-combat lap for every serviced follower, hold or no hold -- the one
        // per-lap seat Actuation owns -- so it is where a Bound Sword/Bow the
        // follower just cast (MFO's gambit or the AI's own; neither passes
        // EquipWeapon) is noticed and DECLARED before the engine's BoundItemEffect
        // equip would be refused as off-set, and where its expiry drops it again.
        // One lap-to-lap compare of the live bound set; a change is ONE
        // re-declaration (send-on-change inside). Cheap: an active-effect scan,
        // no inventory walk, and only with the authority live.
        {
            const auto id = a_follower->GetFormID();
            if (Logistics::EquipAuthorityLive(id)) {
                auto bound = Logistics::LiveBoundWeapons(a_follower);
                auto& seen = g_boundSeen[id];
                if (seen != bound) {
                    seen = std::move(bound);
                    DeclareFromLedger(a_follower, seen.empty() ? "bound weapon ended" : "bound weapon live");
                }
            } else if (auto it = g_boundSeen.find(id); it != g_boundSeen.end()) {
                g_boundSeen.erase(it);
            }
        }
        // STANDING TORCH (feat/mfo-torch-ch17): the OOC torch declaration (Light|Left owned) is built by the service
        // road, which never runs in his own combat -- so a standing one is ended HERE, by one re-declaration (the
        // build declines the torch in combat; send-on-change inside). Cheap: one map find.
        if (Logistics::EquipAuthorityLive(a_follower->GetFormID()) && Logistics::TorchDeclarationDue(a_follower))
            DeclareFromLedger(a_follower, "torch ended");
        // WEIGHTING W1 (cast/EquipWeigh.cpp): every in-combat lap, hold or no hold -- the pending ch.17
        // placements, the ch.26 preference from the ledger, Harbinger's state line and the D4 escalation.
        // No-op unless Harbinger serves ch.26 (ABI >= 22).
        ServicePreference(a_follower);
        // KEEP the hold while the feature is ON and an equip gambit of the forced
        // weapon's OWN category held THIS tick (a_wantStance, set by a fired-or-
        // satisfied equip). RELEASE only when we actually KNOW the condition is
        // false: a_condKnownFalse (the scan ran to completion — Evaluate returns
        // only MATCHING rules, so a scan STOPPED by a higher rule leaves the
        // equip's truth UNKNOWN; releasing then force-unequips the weapon mid-
        // fight the tick a heal/attack preempts — the SEV-2 churn). A category
        // mismatch under condKnownFalse also releases (a stale/flipped record).
        // Feature OFF -> release immediately, regardless of the scan. Decide
        // UNDER the lock, Release OUTSIDE it (Release re-locks -> no self-deadlock).
        // (2026-09-13) FIRST: a claim/lock live on the LEFT hand while the dual-
        // wield left hold survives -> the cast wins, the weapon yields (covers
        // the ComposedCast heal claim, which never passes commitPreempt). Decided
        // outside the lock; Yield locks itself. Ordered BEFORE the release/claim
        // decision so a yield that emptied a left-only entry reads as "nothing
        // forced" and no equipment claim is re-engaged for a dead hold.
        // Review round 2 (marth's ruling): the question is LeftReservedForCast, which
        // for a HEAL claim adds the gambit order (the hold keeps the hand when its
        // rule outranks the heal's) and the pending test (the hold returns once the
        // heal has fired); a two-hander / bow right hold yields to such a heal too.
        bool leftHeld = false, twoHandHeld = false;
        int  holdRule = kNoRule;
        {
            std::scoped_lock lk(g_forcedMx);
            auto it = g_forcedWeapon.find(a_follower->GetFormID());
            if (it != g_forcedWeapon.end()) {
                leftHeld    = it->second.left != nullptr;
                twoHandHeld = TakesBothHands(it->second.right);
                holdRule    = it->second.rule;
            }
        }
        if (leftHeld && LeftReservedForCast(a_follower, holdRule))
            YieldForcedLeftHand(a_follower, "a cast claim is live on the left hand");
        else if (twoHandHeld && HealClaimTakesLeftFrom(a_follower, holdRule))
            YieldForcedLeftHand(a_follower, "a higher-ranked heal claim takes the left hand",
                                /*a_twoHandToo=*/true);
        bool release = false;
        RE::FormID heldWeaponForm = 0;   // captured under the lock; used outside it below
        {
            std::scoped_lock lk(g_forcedMx);
            auto it = g_forcedWeapon.find(a_follower->GetFormID());
            if (it == g_forcedWeapon.end()) {
                // NO LEDGER, BUT MAYBE A SHIELD RANK (MFO-B186 review F1): a top-up over
                // the AI's own one-hander records the shield's rank with no
                // g_forcedWeapon entry, so ReleaseForcedWeapon never runs for it. Apply
                // the same release decision here (kill-switch off, or the condition
                // known false for a one-hander category) or the rank would refuse
                // lower-ranked heals for the rest of the fight.
                if (!Config::g_weaponStyleControl.load() || (a_condKnownFalse && a_wantStance != 1))
                    g_shieldRank.erase(a_follower->GetFormID());
                return;   // nothing forced -> nothing more to do
            }
            // The category of the hold: the right-hand weapon's, or -- a left-
            // only hold (AI-equipped right, MFO-held dual-wield left) -- the
            // left's, which is one-handed melee by construction.
            RE::TESBoundObject* primary = it->second.right ? it->second.right : it->second.left;
            if (!Config::g_weaponStyleControl.load()) {
                release = true;                        // kill-switch: always release
            } else if (a_condKnownFalse) {
                auto* w  = primary ? primary->As<RE::TESObjectWEAP>() : nullptr;
                const int cat = (w && (w->IsBow() || w->IsCrossbow())) ? 2 : 1;
                release = (a_wantStance != cat);       // condition confirmed false / flipped
            }
            // else: scan stopped early -> UNKNOWN -> keep the hold this tick.
            if (!release && primary) heldWeaponForm = primary->GetFormID();
        }
        // A live bound weapon has taken the held weapon's hand: the ch.15 claim
        // admits only the carried form, so keeping it would invite the engine to
        // re-equip that over the bound one. It is re-engaged the first lap after.
        bool boundHoldsIt = false;
        if (!release && heldWeaponForm != 0 && BoundWeaponInHand(a_follower)) {
            auto* hr = a_follower->GetEquippedObject(false);
            auto* hl = a_follower->GetEquippedObject(true);
            boundHoldsIt = !(hr && hr->GetFormID() == heldWeaponForm) && !(hl && hl->GetFormID() == heldWeaponForm);
        }
        if (release) {
            ReleaseForcedWeapon(a_follower);
        } else if (boundHoldsIt) {
            APMFBridge::ReleaseEquipment(a_follower->GetFormID());
        } else if (heldWeaponForm != 0) {
            // APMF ch.15: keep the equipment claim alive for as long as the
            // force-hold holds the hands. ClaimEquipment both ENGAGES it (the
            // first reconcile tick after EquipWeapon sets g_forcedWeapon) and
            // REFRESHES it (every tick after, same "the claim call also
            // refreshes" idiom ClaimOffenseCast uses) -- so there is never a tick
            // where the hold survives but the claim is left to expire under
            // APMFBridge's expiry backstop. That backstop is FacetExpiry()
            // (round-robin-aware), not the flat kExpiry -- this reconcile call is
            // itself one round-robin lap of Scheduler::Tick, same as cast-select,
            // and a flat 500ms sweep proved it could drop a still-wanted claim
            // (Cicero deck capture, 2026-09-05).
            APMFBridge::ClaimEquipment(a_follower->GetFormID(), heldWeaponForm);
        }
    }

    void ClearForcedWeapons() {
        g_offHandRetryAt.clear();   // worker-serial twin of the ledger (revert/load, #4 path)
        g_leftHeldRefusal.clear();
        g_lastLedgerDeclared.clear();   // round 4: the declaration road's ledger mirror + bound set
        g_boundSeen.clear();
        g_boundServed.clear();
        g_lastEquipAsk.clear();
        g_lastB41At.clear();
        ClearSilverEpisodes();      // the silver gambit's episodes (cast/EquipSilver.cpp), session-scoped like the ledger
        ClearWeighing();            // W1: the one-shot placements + the escalation watch (cast/EquipWeigh.cpp)
        std::scoped_lock lk(g_forcedMx);
        g_forcedWeapon.clear();
        g_shieldRank.clear();
        g_pendingLockClears.clear();   // F1: their erase closures went with MainThread::Clear on the same revert
    }

    // T#76 force-hold co-save. Persist the force-equip locks so a load clears the
    // stale ones the .ess carried (the engine's forceEquip serializes; the map
    // does not). INDEPENDENT record — its own version guard + ResolveFormID/DROP.
    // MFO-B20: a PAIR cap -- a dual hold writes TWO (follower, weapon) pairs, so
    // the cap is 2 hands x the FLWR follower cap (kMaxFollowers = 4096,
    // Serialization.cpp, anon-namespace there). The writer clamps to the SAME cap,
    // so the reader accepts every count the writer can emit; above it is only a
    // corrupt record, which still aborts. Was 64 (= 32 dual holders) until 2026-10-01.
    constexpr std::uint32_t kMaxForcedWeapons = 2u * 4096u;

    void CoSaveForcedWeapons(SKSE::SerializationInterface* a_intfc) {
        if (!a_intfc->OpenRecord(kRecForcedWeapon, kForcedWeaponVersion)) {
            spdlog::error("[cosave] OpenRecord('FWPN') failed -- force-holds NOT saved");
            return;
        }
        // SEV-1: SNAPSHOT under the lock, then write from the copy — a lock must
        // never be held across a WriteRecordData (the MSTK/CopyStockGear rule).
        std::vector<std::pair<RE::FormID, RE::FormID>> snap;   // {followerID, weaponID | 0}
        {
            std::scoped_lock lk(g_forcedMx);
            for (const auto& [id, hold] : g_forcedWeapon) {
                if (!Followers::IsPersistableID(id)) continue;   // #9: never write a 0xFF follower
                // LAYOUT UNCHANGED (v1, 2026-09-13): a dual-wield hold is TWO
                // (follower, weapon) pairs, one per held hand -- CoLoad has always
                // released each pair by OBJECT (no slot), so a v1 reader of either
                // vintage clears both. No version bump, no new reader.
                for (RE::TESBoundObject* w : { hold.right, hold.left }) {
                    if (!w) continue;
                    const RE::FormID wid = w->GetFormID();
                    // #9 for the WEAPON too: a player-enchanted/created weapon has a
                    // 0xFF id that ResolveFormID passes through unresolved -> the load
                    // would unequip the WRONG object and the real lock would survive.
                    // Persist weapon=0; CoLoad then sweeps BOTH hands to clear it.
                    snap.emplace_back(id, Followers::IsPersistableID(wid) ? wid : 0u);
                }
            }
            // F1 (review of ca0465c9): a released hold whose lock-clearing unequip is still queued (UnequipLockedHands) is
            // written too, the same pair shape, so a load clears that lock. Normally empty: kSaveGame's drain ran them.
            for (const auto& [seq, p] : g_pendingLockClears) {
                if (!Followers::IsPersistableID(p.follower)) continue;
                for (RE::TESBoundObject* w : { p.right, p.left }) {
                    if (!w) continue;
                    const RE::FormID wid = w->GetFormID();
                    const std::pair<RE::FormID, RE::FormID> pair{ p.follower, Followers::IsPersistableID(wid) ? wid : 0u };
                    if (std::find(snap.begin(), snap.end(), pair) == snap.end()) snap.push_back(pair);
                }
            }
        }
        // MFO-B20: never emit more pairs than CoLoad accepts (it aborts above the
        // cap). Unreachable at party scale; loud if it ever happens. ONLY on this
        // path: stable-sort by follower (the snapshot emits each follower's pairs
        // together, right then left, so stability keeps that hand order) and cut
        // at a follower boundary -- whole followers drop, never half a dual hold,
        // and the cut is deterministic rather than unordered_map order. Ordinary
        // saves are not sorted, so their bytes are unchanged.
        if (snap.size() > kMaxForcedWeapons) {
            std::stable_sort(snap.begin(), snap.end(),
                             [](const auto& a, const auto& b) { return a.first < b.first; });
            std::size_t cut = kMaxForcedWeapons;
            while (cut > 0 && snap[cut - 1].first == snap[cut].first) --cut;
            spdlog::error("[cosave] {} force-hold pair(s) exceed the cap {} -- {} pair(s) NOT saved "
                          "(whole followers, highest FormIDs)",
                          snap.size(), kMaxForcedWeapons, snap.size() - cut);
            snap.resize(cut);
        }
        a_intfc->WriteRecordData(static_cast<std::uint32_t>(snap.size()));
        for (const auto& [id, wid] : snap) {
            a_intfc->WriteRecordData(id);
            a_intfc->WriteRecordData(wid);
        }
        spdlog::info("[cosave] saved {} force-hold(s), schema v{}", snap.size(), kForcedWeaponVersion);
    }

    void CoLoadForcedWeapons(SKSE::SerializationInterface* a_intfc, std::uint32_t /*a_version*/) {
        std::uint32_t count = 0;
        if (!a_intfc->ReadRecordData(count)) return;
        if (count > kMaxForcedWeapons) {
            spdlog::error("[cosave] implausible force-hold count {} -- ABORTING FWPN load", count);
            return;
        }
        std::uint32_t released = 0, dropped = 0;
        for (std::uint32_t i = 0; i < count; ++i) {
            RE::FormID rawFollower = 0, rawWeapon = 0;
            if (!a_intfc->ReadRecordData(rawFollower)) return;
            if (!a_intfc->ReadRecordData(rawWeapon))   return;
            RE::FormID follower = 0, weapon = 0;
            if (!a_intfc->ResolveFormID(rawFollower, follower)) { ++dropped; continue; }   // #8 DROP
            // weapon==0 means "was a created/enchanted (0xFF) weapon at save" —
            // resolve only a real id; anything unresolvable falls to the both-
            // hands sweep so a stale lock still clears.
            if (rawWeapon != 0 && !a_intfc->ResolveFormID(rawWeapon, weapon)) weapon = 0;
            // The lock lives in the actor's inventory extra-data, not the map, so
            // clear it on the follower. Defer to the main thread (the load callback
            // is off it and the actor may not be 3D-loaded yet; the force-unequip
            // is an inventory op). NO map repopulation / erase — the map is empty
            // post-revert, so touching it here would be the only cross-thread
            // access (SEV-1). A session starts hold-free; the equip gambit
            // re-forces next combat if its condition still holds.
            MainThread::Post([follower, weapon]() {
                auto* actor = RE::TESForm::LookupByID<RE::Actor>(follower);
                if (!actor) return;
                auto* mgr = RE::ActorEquipManager::GetSingleton();
                if (!mgr) return;
                // MFO-B257 (review of e06a54f / 67722ac, raised to SEV-3 under the co-save carve-out): only a
                // weapon that ACTUALLY carries the prevent-removal lock is force-unequipped. Under the ch.17
                // authority (and W1 weighting) Harbinger placed the hold NON-forced, so there is no lock and the
                // old unconditional unequip only stripped his weapon on every load. The lock is ExtraCannotWear
                // (extra type 0x3D) on the item's ExtraDataList (ENGINE_NOTES 0.48; mit-3.7 fork
                // ExtraDataTypes.h kCannotWear, ExtraDataList::HasType). FWPN format, versions and reader are
                // byte-identical: only this action changes. Still on the main thread (#62).
                const auto locked = [actor](RE::TESBoundObject* a_obj) {
                    if (!a_obj) return false;
                    const auto inv = InvSnap::Items(actor);
                    const auto it = inv.find(a_obj);
                    if (it == inv.end() || !it->second.second) return false;
                    for (const auto& c : it->second.second->copies)   // main thread: InvSnap::Items read the live list in place
                        if (c.cannotWear) return true;
                    return false;
                };
                bool anyLock = false;
                if (weapon != 0) {
                    if (auto* obj = RE::TESForm::LookupByID<RE::TESBoundObject>(weapon); obj && locked(obj)) {
                        anyLock = true;
                        // The pair carries no hand (layout v1), so name the slot
                        // from the LIVE hands (F4): a form held in the LEFT is
                        // unequipped with the left slot, one in the RIGHT with no
                        // slot (a two-hander / bow has the BothHands slot, unverified) --
                        // BOTH when the same form sits in each hand (a count>=2
                        // same-form dual hold): then the second unequip names the RIGHT
                        // slot (MFO-B23). Held in neither: the
                        // slot-less call by object, exactly as before.
                        const bool inLeft  = actor->GetEquippedObject(true)  == obj;
                        const bool inRight = actor->GetEquippedObject(false) == obj;
                        if (inLeft)  EngineOps::Unequip(actor, obj, 1, Loadout::LeftHandSlot(), true, true);
                        if (inRight) EngineOps::Unequip(actor, obj, 1, inLeft ? Loadout::RightHandSlot() : nullptr, true, true);
                        if (!inLeft && !inRight)
                            EngineOps::Unequip(actor, obj, 1, nullptr, true, true);
                    }
                } else {
                    // Unknown weapon (created/enchanted): force-unequip the held
                    // WEAPON in either hand to clear the lock. #8: the force-hold
                    // only ever locks a weapon, but GetEquippedObject also returns
                    // spells, shields and torches -- unequipping one of those would
                    // strip an unrelated off-hand item on load. Weapons only. The
                    // left hand names its slot (F4).
                    for (bool leftHand : { false, true }) {
                        if (auto* held = actor->GetEquippedObject(leftHand))
                            if (auto* wep = held->As<RE::TESObjectWEAP>(); wep && locked(wep)) {   // MFO-B257: locked only
                                anyLock = true;
                                EngineOps::Unequip(actor, wep, 1,
                                                   leftHand ? Loadout::LeftHandSlot() : nullptr, true, true);
                            }
                    }
                }
                if (anyLock)
                    spdlog::info("[equip] {:08X}: stale force-hold cleared on load", follower);
                else
                    spdlog::info("[equip] {:08X}: force-hold on load: no lock (placed non-forced) -- left in hand", follower);
            });
            ++released;
        }
        spdlog::info("[cosave] loaded {} force-hold(s) to clear on load ({} dropped unresolvable)",
                     released, dropped);
    }

}
