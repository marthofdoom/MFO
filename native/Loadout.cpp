#include "PCH.h"
#include "logistics/InvSnapshot.h"   // INVARIANTS #84: inventory reads through the main-built snapshot
#include "Loadout.h"
#include "Config.h"
#include "Followers.h"
#include "CasterConsent.h"   // v1.0.32: StartCooldown mirrors into the hook's permit
#include "MainThread.h"      // animheal phase 2 (review F2): the DeselectSpell runs on the MAIN thread
#include "EngineOps.h"     // INVARIANTS #83: every engine equip / spell-hand / draw call goes through here (main thread)
#include "apmf/APMFBridge.h"   // MFO-B227 F5: a right-hand heal claim's spell is not deselected
#include "Scheduler.h"       // equip-self-violations: PartyCombat (the shield backstop keys on PARTY combat)
#include "cast/Actuation.h"   // MFO-B227: HealRestreamGap (a heal-displaced left weapon waits out the re-stream gap)
#include "ComposedCast.h"    // review round 2 (marth's ruling): HealTakesLeft suspends the left-hand automation

namespace MFO::Loadout {

    namespace {

        // What MFO displaced, and what it owes back. Transient by construction:
        // this describes a live loadout, and a loadout is engine state that the
        // save already records (INVARIANTS #16). Persisting it would let a stale
        // entry re-equip gear the player has since sold. The obligation is
        // instead RECONSTRUCTED from live state on load -- see Reconcile().
        //
        // MAIN THREAD ONLY: written from Prepare (Scheduler::Tick <- pump task),
        // OnFollowerHit / Tick (queued tasks), ClearTransientState (revert
        // callback). Same discipline as g_followers -- no lock, no cross-thread
        // reader.
        struct Debt {
            RE::TESBoundObject* displacedLeft = nullptr;   // shield or off-hand item
            RE::TESBoundObject* stowedWeapon  = nullptr;   // two-hander taken away
            bool  leftWasShield = false;
            std::chrono::steady_clock::time_point stowedAt{};
            // A hit arrived while a live heal claim's cast was pending on the left
            // hand (ComposedCast::HealTakesLeft): the shield restore it asked for is
            // DEFERRED, and Tick performs it the moment the heal fires or the claim
            // ends (review round 2, marth's ruling: MFO's own non-gambit automation
            // must not undo a live heal claim).
            bool  hitDeferred = false;
            bool  giveBackDeferredLogged = false;   // one log line per deferred 2H give-back
            bool  quietDeferredLogged    = false;   // same, for the heal-quiet deferral
            // Last Tick that saw a heal claim holding / re-streaming the left hand over this debt. The give-backs wait
            // kHealQuietS after it so a heal gambit that re-claims within the lap does not make the bow/weapon
            // draw-and-put-away every 1-2 s (LoreRim 2026-10-18, Auri: 5 restores each re-taken by the next heal).
            std::chrono::steady_clock::time_point healSeenAt{};
            // MFO-B227 (marth 2026-10-11): displacedLeft is a WEAPON a LEFT heal claim's spell took over
            // (Prepare's Caster branch). Tick gives it back as soon as no heal claim stands on the left,
            // not only at combat end.
            bool  healWeapon = false;
        };
        std::unordered_map<RE::FormID, Debt> g_debt;
        // Quiet time with no heal claim on the left hand before a give-back lands (from the heal-gambit cadence in the
        // field: the next heal claim arrived 1-2 s after each restore).
        constexpr float kHealQuietS = 2.0f;

        // SEPARATE from the debt, deliberately. When the follower's own AI
        // takes its weapon back, the debt is settled and its entry erased --
        // but the debounce must still gate the NEXT stow, or we re-stow
        // immediately, the AI re-equips, and the two of us thrash at tick
        // cadence. Exactly the churn fTwoHandedDebounce exists to prevent.
        std::unordered_map<RE::FormID, std::chrono::steady_clock::time_point> g_lastStow;

        // The AI-grace clock -- ALSO separate from the debt, and for the same
        // reason. The first version stored equippedAt inside the Debt, but a
        // debt entry only survives while gear is owed: an empty-handed or
        // sword-only follower's entry is all-null and Tick() settle-erases it
        // within one pump cycle, and a Grip::Caster / alreadyHolding follower
        // never gets an entry at all. SecondsSinceEquip then returned "forever"
        // and the silent cast fired instantly -- the confound rebuilt for
        // exactly the most common grips. The window MFO promises the follower's
        // AI must not be keyed to whether MFO happens to owe them gear.
        std::unordered_map<RE::FormID, std::chrono::steady_clock::time_point> g_equipClock;

        // When each follower may next hold a gambit spell. Separate from the
        // debt, which is about GEAR -- this is about PACING, and it has to
        // outlive an equip/release cycle to mean anything.
        std::unordered_map<RE::FormID, std::chrono::steady_clock::time_point> g_coolUntil;

        // Which spell MFO put in whose hand. NOT part of Debt: debt is about
        // GEAR and is settled as soon as nothing is owed, which for an
        // empty-off-hand caster is one pump wake after the equip. This has to
        // outlive that or the limiter never fires for the followers it matters
        // most for.
        std::unordered_map<RE::FormID, RE::FormID> g_mfoSpell;
        // The RIGHT hand's twin (MFO-B1): the spell MFO put in the RIGHT hand, kept apart from the left
        // entry so a heal in the left and an offense spell in the right each stay takeable-back.
        std::unordered_map<RE::FormID, RE::FormID> g_mfoSpellRight;

        // The vanilla EQUP forms, read from Skyrim.esm's DOBJ record (DNAM
        // `LHEQ` -> 0x13F43, `RHEQ` -> 0x13F42) and confirmed against the EQUP
        // EDIDs ("LeftHand" / "RightHand" / 0x13F44 "EitherHand"). Skyrim.esm is
        // always load index 00, so the runtime FormID is the file FormID.
        constexpr RE::FormID kLeftHandEquipSlot = 0x00013F43;
        constexpr RE::FormID kRightHandEquipSlot = 0x00013F42;

        bool IsTwoHanded(RE::TESForm* a_form) {
            auto* weap = a_form ? a_form->As<RE::TESObjectWEAP>() : nullptr;
            if (!weap) return false;
            switch (weap->GetWeaponType()) {
            case RE::WEAPON_TYPE::kTwoHandSword:
            case RE::WEAPON_TYPE::kTwoHandAxe:
            case RE::WEAPON_TYPE::kBow:
            case RE::WEAPON_TYPE::kCrossbow:
                return true;
            default:
                return false;
            }
        }

        bool IsShield(RE::TESForm* a_form) {
            auto* armo = a_form ? a_form->As<RE::TESObjectARMO>() : nullptr;
            return armo && armo->IsShield();
        }

        // True when the Shield category is in the `denied` mask of the declaration MFO last SENT on this
        // follower's ch.17 claim (false without a claim or before a declaration has gone out) and a_obj
        // is a shield. Shield is the only category MFO ever denies (EquipAuthority.cpp:803).
        bool DeniedByDeclaration(RE::FormID a_id, RE::TESForm* a_obj) {
            return IsShield(a_obj) && APMFBridge::EquipAuthorityDenies(a_id, APMF_API::kEquipCat_Shield);
        }
    }
    // Declared in Loadout.h; defined below the anon namespace. Forward-declared
    // here so RestoreOne (anon, above the definition) can name it.
    const RE::BGSEquipSlot* LeftHandSlot();
    namespace {

        // `a_slot` (Fable F2 on f771399): a displaced LEFT-hand WEAPON must go back
        // to the LEFT -- a slot-less EquipObject on a one-hander lands it in the
        // RIGHT hand (the engine's default), which for a dual-wielder displaces the
        // main-hand weapon at combat end. Shields and a stowed two-hander keep the
        // slot-less call (a shield has its own slot, a two-hander takes both).
        //
        // WEIGHTING W1 (marth 2026-10-12, "Direct equip is going. Harbinger has all the responsibility now."):
        // with Harbinger at ABI >= 22 the give-back is a one-shot ch.17 placement (cast/EquipWeigh.cpp), the
        // same hand, placed by Harbinger's equip pass on his next declaration. a_direct = the DISMISSAL restore
        // (Restore): the ch.17 claim is already released and he is no longer serviced, so nothing would ever
        // declare a placement for him -- that one road keeps the direct call.
        //
        // EQUIP-SELF-VIOLATIONS (marth 2026-10-13: "a claim binds its owner"): an item MFO's OWN ch.17
        // declaration denies (a shield on a no-shield follower) is NEVER given back -- Harbinger refuses
        // that equip, and MFO must not make it. Returns whether an equip / placement was issued.
        bool EquipBack(RE::Actor* a_actor, RE::TESBoundObject* a_obj,
                       const RE::BGSEquipSlot* a_slot = nullptr, bool a_direct = false) {
            if (!a_actor || !a_obj) return false;
            if (DeniedByDeclaration(a_actor->GetFormID(), a_obj)) {
                spdlog::info("[loadout] {:08X} give-back of {:08X} SKIPPED: its category is denied by MFO's own "
                             "equip declaration", a_actor->GetFormID(), a_obj->GetFormID());
                return false;
            }
            if (!a_direct && Actuation::WeighingEquips()) {
                const bool leftHand = a_slot != nullptr && a_slot == LeftHandSlot();
                Actuation::WantPlacement(a_actor->GetFormID(), a_obj->GetFormID(),
                                         Actuation::PlacementSlotFor(a_obj, leftHand), "cast gear give-back");
                return true;
            }
            auto* mgr = RE::ActorEquipManager::GetSingleton();
            if (!mgr) return false;
            EngineOps::Equip(a_actor, a_obj, 1, a_slot);
            return true;
        }

        // MFO-B22 (review of e06a54f, SEV-4): under weighting EquipBack only ASKS for a ch.17 placement, so
        // a log line must not claim the item is back. "restored" (direct) / "placement asked" (W1).
        const char* RestoreVerb() { return Actuation::WeighingEquips() ? "placement asked" : "restored"; }

        // Hand everything back for ONE follower. Returns what it restored, for
        // the log.
        int RestoreOne(RE::FormID a_id, bool a_direct = false) {
            auto it = g_debt.find(a_id);
            if (it == g_debt.end()) return 0;

            auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_id);
            int n = 0;
            if (actor) {
                if (it->second.stowedWeapon)  {
                    if (EquipBack(actor, it->second.stowedWeapon, nullptr, a_direct)) ++n;
                    // ARM THE DEBOUNCE HERE, NOT AT STOW TIME. Both used to read
                    // the same clock, so the weapon was handed back at exactly
                    // the moment a re-stow became legal again -- a still-true
                    // rule re-stowed on the very next tick, and the follower
                    // held their greatsword for one tick in every six seconds.
                    // The debounce is a floor on how often we TAKE it, so it
                    // starts when they get it back.
                    g_lastStow[a_id] = std::chrono::steady_clock::now();
                }
                if (auto* left = it->second.displacedLeft) {
                    // A weapon displaced from the LEFT hand returns to the LEFT hand
                    // (F2); anything else (shield, torch) keeps the default call.
                    if (EquipBack(actor, left, left->As<RE::TESObjectWEAP>() ? LeftHandSlot() : nullptr, a_direct)) ++n;
                }
            }
            g_debt.erase(it);
            // The restore displaced MFO's spell, so the AI window it measured is
            // over; the next equip arms a fresh one.
            g_equipClock.erase(a_id);
            return n;
        }

    }

    // PUBLIC since 2026-09-13 (was file-local in the anon namespace above):
    // Actuation.cpp's dual-wield LEFT-hand weapon equip targets the very slot
    // form the spell equips in Prepare() below use. ONE implementation, so the
    // form it names is the same in every caller.
    const RE::BGSEquipSlot* LeftHandSlot() {
        // Resolved by FormID, NOT through BGSDefaultObjectManager::GetObject.
        // The pinned CommonLib (3.7.0) implements IsObjectInitialized(idx) as
        // `RelocateMember<bool*>(this, 0xB80, 0xBA8)[idx]`: it DEREFERENCES
        // the 8 bytes at +0xB80 as a `bool*` and indexes THAT. Measured
        // against both unpacked binaries (ctor memset + Load + InitItemImpl;
        // Docs/ADDRESS-TABLE-2026-09-15.md row "BGSDefaultObjectManager::
        // objects[] / objectInit[] count": 364 on 1.5.97, 366 on 1.6.1170, 372
        // on 1.7.104; the engine's own GetLeftHandSlot, SE 0x3315F0, reads
        // `[dom+0xB93]` = objectInit[19] then `[dom+0xB8]` = objects[19]):
        //   1.5.97   objects[364] @ +0x20..+0xB80, objectInit[364] @ +0xB80
        //   1.6.1170 objects[366] @ +0x20..+0xB90, objectInit[366] @ +0xB90
        // So on 1.5.97 the read turns the first eight init bools into the
        // poison pointer 0x0101010101010101 and faults (the T#67 crash reports).
        //
        // ON 1.6.1170 IT ALWAYS RETURNED nullptr IN THE FIELD (Fable, round 2 of
        // feat/mfo-1.5.97-pass, measured 2026-09-15): +0xB80 there is
        // objects[364], and the engine's DOBJ tag table (stride 24, .data; AE
        // index 19 = LHEQ, 20 = RHEQ, 364 = HMAE, 365 = MHFL, 366 entries)
        // makes that DOBJ `HMAE` = Update.esm FLST 0x01003275, whose record
        // header flags are 0x0 -- so `((bool*)objects[364])[19]` is byte 3 of a
        // zero formFlags word: 0, "not initialized", nullptr. Every spell equip
        // on 1.6.1170 therefore ran `EquipSpell(actor, spell, nullptr)` (the
        // engine's helper, AE 0x6CAB20, then picks the hand itself for an
        // EitherHand spell) and Actuation's EquipLeftHeld (`if (!slot) return
        // false`) never fired. THIS FormID lookup is the first build where the
        // LeftHand slot actually reaches the engine on 1.6.1170; MAP.md's
        // RUNTIME GATES entry lists what that switches on there.
        //
        // The engine's own InitItemImpl fills objects[19] with LookupByID
        // (DOBJ.LHEQ), i.e. exactly this lookup, so the slot the engine calls
        // "left" IS this form on both runtimes and the lookup has no layout to
        // get wrong.
        // (The <d3d11.h> GetObject -> GetObjectW hijack noted in Board.cpp's
        // banner, ENGINE_NOTES §9, no longer matters here: nothing in this TU
        // names GetObject any more.)
        return RE::TESForm::LookupByID<RE::BGSEquipSlot>(kLeftHandEquipSlot);
    }

    // The RIGHT-hand twin (MFO-B23): Skyrim.esm EQUP "RightHand" 0x00013F42, DOBJ
    // `RHEQ` (index 20, kRightHandEquip; see the table note above). Same FormID
    // lookup as LeftHandSlot, for the same reason (no GetObject read).
    const RE::BGSEquipSlot* RightHandSlot() {
        return RE::TESForm::LookupByID<RE::BGSEquipSlot>(kRightHandEquipSlot);
    }

    Hands Read(RE::Actor* a_actor, RE::SpellItem* a_spell) {
        Hands h;
        if (!a_actor) return h;

        h.right = a_actor->GetEquippedObject(false);
        h.left  = a_actor->GetEquippedObject(true);
        h.leftIsShield = IsShield(h.left);

        // Already holding the exact spell we want: the FREE case this whole
        // policy is built around.
        if (a_spell && (h.left == a_spell || h.right == a_spell)) {
            h.alreadyHolding = true;
            h.grip = Grip::Caster;
            return h;
        }

        // A follower already holding a spell CHOSE that, or MFO gave it to them
        // last tick. Either way their hands are not ours to rearrange
        // (DESIGN §4.5b's "caster: nothing to do" row).
        if ((h.left  && h.left->As<RE::SpellItem>()) ||
            (h.right && h.right->As<RE::SpellItem>())) {
            h.grip = Grip::Caster;
            return h;
        }

        if (IsTwoHanded(h.right)) h.grip = Grip::TwoHanded;
        else if (h.right)         h.grip = Grip::OneHanded;
        else                      h.grip = Grip::Empty;
        return h;
    }

    namespace {

        // Vanilla Skyrim.esm Dual Casting perks, one per school (verified
        // against the shipped ESM's own FormIDs -- a contiguous authoring
        // block 000153CD..000153D1: Alteration, Conjuration, Destruction,
        // Illusion, Restoration, immediately followed by Impact 000153D2).
        // No INI override: unlike Config::g_merchantPerkID (Logistics_
        // Economy.cpp), which was made overridable because something already
        // consumed it, PlanCastHand/CanDualCast have no live executing
        // caller yet (see Loadout.h's HandPick::DualCast doc) -- add one if
        // a perk-overhaul's relocated forms ever need it, matching that
        // exact idiom.
        RE::TESForm* DualCastPerkForSchool(RE::ActorValue a_school) {
            using AV = RE::ActorValue;
            std::uint32_t id = 0;
            switch (a_school) {
            case AV::kAlteration:  id = 0x000153CD; break;
            case AV::kConjuration: id = 0x000153CE; break;
            case AV::kDestruction: id = 0x000153CF; break;
            case AV::kIllusion:    id = 0x000153D0; break;
            case AV::kRestoration: id = 0x000153D1; break;
            default: return nullptr;
            }
            return RE::TESForm::LookupByID(id);
        }

    }

    namespace {
        // Does a_actor own the REAL dual-casting perk for a_spell's OWN magic school? (The perk half of
        // CanDualCast, shared with DualCastMagickaCost.)
        bool OwnsDualCastPerk(RE::Actor* a_actor, RE::SpellItem* a_spell) {
            if (!a_actor || !a_spell) return false;

            // The spell's OWN school (same read as Logistics_Cast.cpp's
            // TargetMagicSchool: the costliest effect's base MGEF "Magic Skill").
            // A spell with no school (kNone) never dual-casts.
            const auto* eff  = a_spell->GetCostliestEffectItem();
            const auto* mgef = eff ? eff->baseEffect : nullptr;
            const auto school = mgef ? mgef->data.associatedSkill : RE::ActorValue::kNone;

            auto* perk = DualCastPerkForSchool(school);
            auto* perkForm = perk ? perk->As<RE::BGSPerk>() : nullptr;
            if (!perkForm) return false;

            // Followers can carry a perk on their base TESNPC template (shared by
            // multiple NPCs) as well as their own runtime perk list -- HasPerk
            // alone under-reports the template case (the OwnsExactPerk idiom
            // already used for the merchant-perk-bypass check, Logistics_
            // Economy.cpp / ProgAllocator.cpp).
            auto* base = a_actor->GetActorBase();
            return a_actor->HasPerk(perkForm) ||
                   (base && base->GetPerkIndex(perkForm).has_value());
        }

        // fMagicDualCastingCostMult -- hardcoded to Skyrim.esm's shipped value (2.8, not the Creation Kit's 1.5
        // default) rather than read live, matching how fBarterMax/fBarterMin are already hardcoded to their
        // vanilla GMST values elsewhere (Logistics_Economy.cpp) instead of introducing a new live-GMST-read
        // pattern for one call site.
        constexpr float kDualCastCostMult = 2.8f;

        // The engine's two-hand cost (single x mult) plus the parity surcharge of ONE single cast: the top-up MFO adds
        // is the single-cast delta (dual billing is not modelled, MFO-B614). The total is capped at his full pool too.
        float DualGateCost(RE::Actor* a_actor, RE::SpellItem* a_spell, float a_mult) {
            const float engine = a_spell->CalculateMagickaCost(a_actor);
            const float total  = engine * a_mult + (CostParity::GateCost(a_actor, a_spell) - engine);
            return CostParity::CappedCost(a_actor, engine * a_mult, total);
        }
    }

    bool CanDualCast(RE::Actor* a_actor, RE::SpellItem* a_spell) {
        if (!OwnsDualCastPerk(a_actor, a_spell)) return false;

        auto* avo = a_actor->AsActorValueOwner();
        if (!avo) return false;

        // Dual-casting's real cost is CalculateMagickaCost's single-hand
        // figure (skill-discounted, per-actor) times the vanilla GMST
        // fMagicDualCastingCostMult (kDualCastCostMult above), plus MFO's
        // parity top-up (DualGateCost).
        const float have = avo->GetActorValue(RE::ActorValue::kMagicka);
        return have >= DualGateCost(a_actor, a_spell, kDualCastCostMult);
    }

    float DualCastMagickaCost(RE::Actor* a_actor, RE::SpellItem* a_spell, bool& a_perk) {
        a_perk = false;
        if (!a_actor || !a_spell) return 0.0f;
        a_perk = OwnsDualCastPerk(a_actor, a_spell);
        // With the perk: the empowered dual cast, CalculateMagickaCost x the GMST mult (as CanDualCast). Without
        // it a claim on both hands is two independent single-hand casts, one per hand, each at the single cost.
        return DualGateCost(a_actor, a_spell, a_perk ? kDualCastCostMult : 2.0f);
    }

    HandPick PlanCastHand(RE::Actor* a_actor, RE::SpellItem* a_spell, bool a_weaponHandActive) {
        // HARD RULE, non-negotiable: a weapon (or an equip gambit about to
        // reassert one) owns the right hand -- spells claim LEFT ONLY,
        // always. See Loadout.h's HandPick::Left / APMFBridge::
        // kApmfHandLeft's doc for the deck-proven failure this closes.
        if (a_weaponHandActive) return HandPick::Left;

        // Both hands genuinely free: a pure caster. One spell wanted -> a
        // free off-hand with the real dual-cast perk and pool to back it is
        // the wrong case to default to a single-hand cast in -- assume
        // dual-cast. Otherwise either hand serves (a second, different
        // spell wanted the same tick takes the other -- the caller's call).
        return CanDualCast(a_actor, a_spell) ? HandPick::DualCast : HandPick::EitherFree;
    }

    Ready Prepare(RE::Actor* a_actor, RE::SpellItem* a_spell, std::string& a_why,
                  LeftHandYield a_yieldLeft, bool a_healClaimLive, bool a_rightHand) {
        if (!a_actor || !a_spell) { a_why = "no actor or spell"; return Ready::Failed; }

        // NEVER grant a spell the follower does not know (INVARIANTS #20,
        // DESIGN §5.4). A rule they cannot run FAILS and says so -- that is the
        // competence gate, not a problem to paper over.
        if (!a_actor->HasSpell(a_spell)) {
            a_why = "follower does not know this spell";
            return Ready::Failed;
        }

        const auto id  = a_actor->GetFormID();
        const auto now = std::chrono::steady_clock::now();

        const auto hands = Read(a_actor, a_spell);
        // The LEFT heal claim's Prepare (a_healClaimLive; every heal-claim caller passes it
        // with the claim live) prepares the LEFT hand: the copy a second recipient's RIGHT
        // heal holds is not this hand's (review F6 on 9895a53, feat/mfo-perhand-heal), so
        // only the left answers "already holding" for it. Every other caller is unchanged.
        // MFO-B1: the target hand's own copy answers it for a heal claim (the LEFT's, or for a
        // RIGHT target the RIGHT's); any other caller is satisfied by the spell in either hand.
        if (hands.alreadyHolding && (!a_healClaimLive || (a_rightHand ? hands.right : hands.left) == a_spell)) {
            // Spell already in hand: the AI window starts the first time a rule
            // WANTS this cast, not before. try_emplace -- re-arming every tick
            // would mean the window never elapses.
            g_equipClock.try_emplace(id, now);
            return Ready::AlreadyReady;
        }

        // MFO-B1 (review SEV-2): a RIGHT target never displaces a weapon. Read() reports Grip::Caster whenever
        // EITHER hand holds a spell, so a heal in the left and a sword in the right reads as Caster and would
        // reach the Caster branch's EquipSpell: test the right hand's object itself, before any equip.
        if (a_rightHand && hands.right && hands.right->As<RE::TESObjectWEAP>()) {
            a_why = "right hand holds a weapon -- not displacing it";
            return Ready::Debounced;
        }

        auto existing = g_debt.find(id);

        // Already holding a DIFFERENT spell (alreadyHolding was false above, so
        // it is NOT the gambit spell). Historically MFO left their hands alone
        // to avoid orphaning a gear ledger entry -- but that left a cast-control
        // follower standing there with their AI's OWN spell in hand, denied/
        // aborted, inactive (deck 2026-08-06, "wrong spell equipped, doing
        // nothing"). A spell->spell swap displaces NO gear, so there is no ledger
        // to orphan: when cast control is engaged, REPLACE their spell with the
        // gambit's so their AI casts what the gambit dictates (active, right
        // animation, nothing to suppress). EquipSpell is a no-op once it sticks,
        // so this only re-fires while the AI keeps swapping back. (v1.0.36.)
        if (hands.grip == Grip::Caster) {
            const int castLvl = Config::g_castControl.load();
            if (castLvl > 0) {
                if (auto* m = RE::ActorEquipManager::GetSingleton()) {
                    // POINT OF NO RETURN (F1): the left hand is taken on the next
                    // line, so MFO's own left weapon hold yields here and not
                    // earlier. No debt is booked on this branch (spell->spell swap).
                    // MFO-B227 (marth 2026-10-11): a LEFT heal claim's spell takes the left over a WEAPON the
                    // follower holds there (the heal only sat in the RIGHT hand, which reads as Caster). That
                    // weapon is owed back: booked as gear debt, given back when the heal claim ends (Tick).
                    // MFO's own left weapon hold (the yield) is not the follower's gear: no debt for it.
                    // MFO-B1: a RIGHT target takes neither the left hand's weapon nor its yield.
                    RE::TESBoundObject* healDisplaced = nullptr;
                    if (!a_rightHand && a_healClaimLive && hands.left && hands.left != a_spell && hands.left->As<RE::TESObjectWEAP>())
                        healDisplaced = hands.left->As<RE::TESBoundObject>();
                    if (a_yieldLeft && !a_rightHand) {
                        RE::TESBoundObject* yl = nullptr;
                        RE::TESBoundObject* yr = nullptr;
                        if (a_yieldLeft(a_actor, &yl, &yr) && yl && yl == healDisplaced) healDisplaced = nullptr;
                    }
                    EngineOps::EquipSpell(a_actor, a_spell, a_rightHand ? RightHandSlot() : LeftHandSlot());
                    EngineOps::DrawHands(a_actor, true);
                    if (healDisplaced) {
                        auto& hd = g_debt[id];
                        if (!hd.displacedLeft) {   // never overwrite an unpaid left debt
                            hd.displacedLeft = healDisplaced;
                            hd.leftWasShield = false;
                            hd.healWeapon    = true;
                            hd.hitDeferred   = false;
                            spdlog::info("[loadout] {:08X} heal claim took the LEFT hand over weapon {:08X}: booked as "
                                         "owed gear, given back when the heal ends", id, healDisplaced->GetFormID());
                        }
                    }

                    // EXACT MODE (level 4) ONLY: neutralize a competing spell left in
                    // the OTHER (right) hand. EquipSpell above only ever targets the
                    // LEFT slot, so a follower's own spell sitting in the RIGHT hand
                    // survives the swap untouched -- their AI keeps re-selecting it
                    // and getting denied by CasterConsent's exclusivity gate
                    // (CasterConsent.cpp ~:560), charging and never releasing instead
                    // of ever casting the gambit spell (the owned-cast regression,
                    // fixed 2026-09-02). DeselectSpell, NOT UnequipObject -- a
                    // hand-held spell is *selected*, not inventory-equipped
                    // (Reconcile's note below has the same call). Gated to level 4
                    // only: looser levels deliberately leave a category (heals,
                    // buffs...) to the AI's own hand (CastExempt), and stripping the
                    // other hand there would take that category away too.
                    // MFO-B227 F5: not while a RIGHT-hand heal claim names that spell (or its proxy): that
                    // claim IS the right hand's cast (the per-hand heal road's second recipient).
                    // MFO-B1: the OTHER hand is the one to neutralize (the target hand just took the gambit
                    // spell), and never while a claim of ours holds it: a heal claim (or its proxy) on that
                    // hand, or an offense claim naming that very spell there, IS that hand's cast.
                    if (castLvl >= 4) {
                        auto* otherForm = a_rightHand ? hands.left : hands.right;
                        if (otherForm && otherForm != a_spell) {
                            const auto oid   = otherForm->GetFormID();
                            const auto ohand = a_rightHand ? APMFBridge::kApmfHandLeft : APMFBridge::kApmfHandRight;
                            // An offense claim holds that hand only when ITS spell (or proxy) is the one
                            // in it: this tick's own dual claim fills both slots, and the follower's own
                            // spell in the other hand must still be deselected (the 2026-09-02 regression).
                            const auto ohandIdx = a_rightHand ? Actuation::kHandLeft : Actuation::kHandRight;
                            const bool otherClaim =
                                APMFBridge::GetHealCastSpell(id, ohand) == oid ||
                                APMFBridge::GetHealCastProxy(id, ohand) == oid ||
                                APMFBridge::GetOffenseCastProxy(id, ohand) == oid ||
                                Actuation::CastLockClaimStamp(id, ohandIdx, oid) !=
                                    std::chrono::steady_clock::time_point{};
                            if (!otherClaim)
                                if (auto* other = otherForm->As<RE::SpellItem>())
                                    EngineOps::DeselectSpell(a_actor, other);
                        }
                    }

                    g_equipClock.try_emplace(id, now);
                    a_why = "replaced their own spell with the gambit spell";
                    return Ready::AlreadyReady;
                }
            }
            g_equipClock.try_emplace(id, now);   // control off -> leave their hands alone
            a_why = "already holding a spell -- not rearranging their hands";
            return Ready::AlreadyReady;
        }

        // RATE LIMIT (fCastCooldown). After a cast, StartCooldown stamps
        // g_coolUntil; until it expires MFO does not put a spell back into an
        // empty/weapon hand, so casts pace at the configured interval and the
        // follower fights normally in between. Placed AFTER the already-holding
        // and own-spell returns above, so a spell currently in hand is left
        // alone -- this only gates a NEW equip. This is what makes fCastCooldown
        // an actual knob instead of a timer nothing reads.
        if (CoolingDown(id)) {
            a_why = "cast cooling down";
            return Ready::Debounced;
        }

        // MFO-B1: a RIGHT-hand target. The right hand is free of any weapon by the caller's hand policy
        // (PlanCastHand / the weapon-hand rule), so nothing is displaced and no gear debt is booked or
        // consulted: the left hand (a shield, an in-flight heal) is not touched, and the left-hold
        // yield is not called. A weapon that DID appear in the right (a race with the equip gambit) is
        // never displaced for a spell: Debounced, retried next lap.
        if (a_rightHand) {
            if (hands.grip == Grip::OneHanded || hands.grip == Grip::TwoHanded) {
                a_why = "right hand holds a weapon -- not displacing it";
                return Ready::Debounced;
            }
            auto* rmgr = RE::ActorEquipManager::GetSingleton();
            if (!rmgr) { a_why = "no equip manager"; return Ready::Failed; }
            EngineOps::EquipSpell(a_actor, a_spell, RightHandSlot());
            EngineOps::DrawHands(a_actor, true);
            g_equipClock[id] = now;
            g_mfoSpellRight[id] = a_spell->GetFormID();
            return Ready::Equipped;
        }

        if (hands.grip == Grip::TwoHanded) {
            // A two-hander must be STOWED to cast: visible, interrupts the
            // attack, and a frequently-firing rule would leave them endlessly
            // sheathing. The debounce is a floor on how often MFO will pay
            // that, independent of the rule's own suppression window.
            const auto stow = g_lastStow.find(id);
            const float since = stow != g_lastStow.end()
                                  ? std::chrono::duration<float>(now - stow->second).count()
                                  : 1.0e9f;
            if (since < Config::g_twoHandedDebounce.load()) {
                a_why = "two-handed debounce";   // stable: the transition logger compares reasons
                return Ready::Debounced;
            }
        }

        // NEVER overwrite an unpaid debt. If we already owe this follower
        // something, we are not taking anything else from them.
        //
        // ONE EXCEPTION, AND IT TAKES NOTHING (review round 2, R2-1): a LIVE heal
        // claim (a_healClaimLive: it exists because its rule won the gambit order)
        // whose spell left the hand -- the post-fire take-back, a stream-cap cycle,
        // a re-claim -- while the debt MFO booked for the follower's own left item
        // is still open. With the left hand EMPTY and no two-hander in the right,
        // EquipSpell displaces nothing, so there is no second debt to overwrite the
        // first: the ledger entry is left exactly as it is (RestoreOne /
        // OnFollowerHit / Tick still repay it). Without this the heal was claimed,
        // its left hand empty and no heal landed until combat end.
        const bool debtOpen = existing != g_debt.end() &&
                              (existing->second.displacedLeft || existing->second.stowedWeapon);
        const bool refillEmptyLeft = debtOpen && a_healClaimLive && !hands.left &&
                                     hands.grip != Grip::TwoHanded;
        if (debtOpen && !refillEmptyLeft) {
            a_why = "already owe this follower gear -- not displacing more";
            return Ready::Debounced;
        }

        auto* mgr = RE::ActorEquipManager::GetSingleton();
        if (!mgr) { a_why = "no equip manager"; return Ready::Failed; }

        if (refillEmptyLeft) {
            // The point of no return, as below: a hold the ledger still names for
            // the left hand yields (it is not in the hand, so nothing is booked).
            if (a_yieldLeft) a_yieldLeft(a_actor, nullptr, nullptr);
            EngineOps::EquipSpell(a_actor, a_spell, LeftHandSlot());
            EngineOps::DrawHands(a_actor, true);
            g_equipClock[id] = now;              // a fresh equip, a fresh AI window
            g_mfoSpell[id] = a_spell->GetFormID();
            a_why = "heal re-equipped into the EMPTY left hand (live heal claim; the open gear "
                    "debt is kept, nothing displaced)";
            return Ready::Equipped;
        }

        // Work out what we are about to displace, but do NOT record it until the
        // equip actually happens -- a ledger entry for a displacement that never
        // occurred makes us "restore" gear the follower never lost.
        RE::TESBoundObject* willDisplaceLeft = nullptr;
        RE::TESBoundObject* willStowWeapon   = nullptr;
        if (hands.grip == Grip::TwoHanded) {
            willStowWeapon = hands.right ? hands.right->As<RE::TESBoundObject>() : nullptr;
        } else if (hands.left) {
            willDisplaceLeft = hands.left->As<RE::TESBoundObject>();
            // EQUIP-SELF-VIOLATIONS: a shield MFO's own declaration denies is not a debt -- the engine
            // equipped it against the declaration and the give-back would be a refused equip.
            if (willDisplaceLeft && DeniedByDeclaration(id, willDisplaceLeft)) {
                spdlog::info("[loadout] {:08X} displaced {:08X} is denied by MFO's own equip declaration "
                             "-- no give-back debt booked", id, willDisplaceLeft->GetFormID());
                willDisplaceLeft = nullptr;
            }
        }

        // POINT OF NO RETURN (F1): every refusal above has had its say, the spell
        // takes the left hand on the next line -- MFO's own left weapon hold
        // yields NOW. Its unequip is queued, so Read()'s synchronous view above
        // still showed that weapon in the left: a true return means the left item
        // was MFO's OWN hold, not gear the follower loses -- book NO debt for it
        // (F2), or the repay hands MFO's released weapon back at combat end.
        // A two-hander / bow HOLD yielded to a higher-ranked heal claim (review round
        // 2, marth's ruling) is MFO's own hold too: no stow debt either -- the equip
        // gambit puts it back itself once the heal has fired.
        // MFO-B187: only the item the yield actually released is MFO's own hold. A
        // stray ledger hold that is not in the hand must not null the debt for the
        // follower's OWN left item / two-hander (the old code nulled both on any
        // true return).
        {
            RE::TESBoundObject* yieldedLeft  = nullptr;
            RE::TESBoundObject* yieldedRight = nullptr;
            if (a_yieldLeft && a_yieldLeft(a_actor, &yieldedLeft, &yieldedRight)) {
                if (yieldedLeft && yieldedLeft == willDisplaceLeft)  willDisplaceLeft = nullptr;
                if (yieldedRight && yieldedRight == willStowWeapon) willStowWeapon   = nullptr;
            }
        }

        EngineOps::EquipSpell(a_actor, a_spell, LeftHandSlot());
        EngineOps::DrawHands(a_actor, true);

        auto& debt = g_debt[id];
        debt.displacedLeft = willDisplaceLeft;
        debt.stowedWeapon  = willStowWeapon;
        debt.leftWasShield = hands.leftIsShield;
        debt.stowedAt      = now;
        debt.hitDeferred   = false;
        debt.giveBackDeferredLogged = false;
        debt.quietDeferredLogged = false;
        // A FRESH equip gets a FRESH window -- plain assignment, unlike the
        // AlreadyReady try_emplace above.
        g_equipClock[id] = now;
        // Only a TWO-HANDED stow arms the debounce. The off-hand swap is free
        // by design, and letting it set the clock would spuriously block a real
        // stow for the next 6 s.
        if (willStowWeapon) g_lastStow[id] = now;

        g_mfoSpell[id] = a_spell->GetFormID();
        return Ready::Equipped;
    }

    namespace {
        // Take back the spell MFO recorded for ONE hand (a_right: the RIGHT-hand entry, MFO-B1). The
        // bookkeeping erase is the caller's; this is the hand read + deselect.
        void TakeBackHand(RE::FormID a_actorID, RE::FormID a_spellID, bool a_right) {
            auto* spell = RE::TESForm::LookupByID<RE::SpellItem>(a_spellID);
            if (!spell) return;

            // Only if it is still OUR spell in that hand. Their own AI may have
            // swapped since, and unequipping a choice they made is not ours to do.
            //
            // ON THE MAIN THREAD (animheal phase 2, review F2). Every caller of this
            // runs on the AddTask job worker (the [cast] SpellSink task, the Scheduler's
            // H3 release, CastOn's magicka refusals), and DeselectSpell is an equip-
            // state write -- the #62 off-main-equip class (memory off-main-equip-
            // invisible-head). The bookkeeping above stays on the worker that owns it;
            // the hand read and the deselect move to main, where the "still ours"
            // test is also exact. By FormID, re-resolved there. VR has no pump (Post is
            // a documented no-op): run it direct there, as before.
            const RE::FormID spellID = spell->GetFormID();
            // A RIGHT-hand heal claim naming the SAME spell (a second heal recipient,
            // feat/mfo-perhand-heal): DeselectSpell names a spell, not a hand, so it is
            // not proven to leave the right hand's copy alone. Read on the worker.
            // (MFO-B1: for the RIGHT entry the mirror: a copy in the LEFT is left alone.)
            const bool rightHealSame =
                APMFBridge::GetHealCastSpell(a_actorID, APMFBridge::kApmfHandRight) == spellID;
            auto takeBack = [a_actorID, spellID, rightHealSame, a_right]() {
                auto* a  = RE::TESForm::LookupByID<RE::Actor>(a_actorID);
                auto* sp = RE::TESForm::LookupByID<RE::SpellItem>(spellID);
                // a_right: GetEquippedObject(false) is the right hand, (true) the left.
                if (!a || !sp || a->GetEquippedObject(!a_right) != sp) return;
                if (a_right) {
                    if (a->GetEquippedObject(true) == sp) return;   // skip: the left hand holds a copy
                } else if (rightHealSame && a->GetEquippedObject(false) == sp) {
                    return;   // skip: the right heal holds it
                }
                EngineOps::DeselectSpell(a, sp);
                spdlog::debug("[loadout] {:08X} -- {} taken back{}", a_actorID,
                              sp->GetName() ? sp->GetName() : "?", a_right ? " (right hand)" : "");
            };
            if (MainThread::IsInstalled()) MainThread::Post(std::move(takeBack));
            else                           takeBack();
        }

        // a_left / a_right select which recorded entries to release (MFO-B1: ReleaseSpellIf names ONE spell
        // and must not take back the other hand's).
        void ReleaseHands(RE::FormID a_actorID, bool a_left, bool a_right) {
            const auto itL = g_mfoSpell.find(a_actorID);
            const auto itR = g_mfoSpellRight.find(a_actorID);
            const bool haveL = a_left && itL != g_mfoSpell.end();
            const bool haveR = a_right && itR != g_mfoSpellRight.end();
            if (!haveL && !haveR) return;

            // MINIMUM HOLD. Releasing inside the grace would yank the spell before
            // the window their AI was just promised, and can interrupt a cast
            // already in flight. It also bounds churn: a condition flickering at
            // service cadence can cost at most one equip/release per grace period,
            // where before it could cost one per tick.
            if (SecondsSinceEquip(a_actorID) < Config::g_aiCastGrace.load()) return;

            const RE::FormID leftSpell  = haveL ? itL->second : 0;
            const RE::FormID rightSpell = haveR ? itR->second : 0;
            if (haveL) g_mfoSpell.erase(itL);
            if (haveR) g_mfoSpellRight.erase(itR);
            g_equipClock.erase(a_actorID);
            if (leftSpell)  TakeBackHand(a_actorID, leftSpell, false);
            if (rightSpell) TakeBackHand(a_actorID, rightSpell, true);

            // DELIBERATELY NOT restoring displaced gear here.
            //
            // A cooldown cycle releases and re-equips every few seconds, so forcing
            // a shield back each time would equip/unequip it for the whole fight --
            // exactly the churn §4.5b's deferred restore exists to avoid. The gear
            // has its own triggers and they are better ones: on the next hit, at
            // combat end, and on dismissal. This only takes back the SPELL.
        }
    }

    void ReleaseSpell(RE::FormID a_actorID, bool a_includeRight) {
        // LEFT only unless the caller opts in (MFO-B1 review SEV-3): this runs on every cast fire
        // (StartCooldown) and a left heal firing must not strip a right offense spell mid-charge.
        ReleaseHands(a_actorID, true, a_includeRight);
    }

    void ReleaseSpellIf(RE::FormID a_actorID, RE::FormID a_spell) {
        if (a_spell == 0) return;
        const auto itL = g_mfoSpell.find(a_actorID);
        const auto itR = g_mfoSpellRight.find(a_actorID);
        const bool left  = itL != g_mfoSpell.end() && itL->second == a_spell;
        const bool right = itR != g_mfoSpellRight.end() && itR->second == a_spell;
        if (!left && !right) return;
        ReleaseHands(a_actorID, left, right);
    }

    void StartCooldown(RE::FormID a_actorID, bool a_release) {
        const float cd = Config::g_castCooldown.load();
        if (cd <= 0.0f) return;
        g_coolUntil[a_actorID] = std::chrono::steady_clock::now() +
                                 std::chrono::milliseconds(static_cast<int>(cd * 1000.0f));
        // NO CONSENT MIRROR (2026-09-23). v1.0.32 also stamped this deadline
        // onto CasterConsent's latch so the thunk denied the gambit spell until
        // it expired. That pacing deny is deleted -- it was pacing an
        // already-charged spell for seconds in every window where no client
        // cast claim was live. THIS cooldown, the re-EQUIP debounce below, is a
        // different dial and it stays.
        // Taking the spell back IS the rate limit -- they cannot cast what they
        // are not holding. Leaving it in hand and merely declining to re-equip
        // would pace MFO and do nothing about their AI.
        // a_release false (animheal phase 2, review F2): the fire of a LIVE claimed
        // CONCENTRATION heal. Its TESSpellCastEvent arrives when the channel STARTS,
        // so taking the spell back here cut the channel after its first beat. The
        // heal claim's end takes it back instead (ComposedCast::End ->
        // ReleaseSpellIf). The cooldown stamp above still lands.
        if (a_release) ReleaseSpell(a_actorID);
    }

    bool CoolingDown(RE::FormID a_actorID) {
        const auto it = g_coolUntil.find(a_actorID);
        return it != g_coolUntil.end() && std::chrono::steady_clock::now() < it->second;
    }

    void ArmGrace(RE::FormID a_actorID) {
        // Deliberately an overwrite, not try_emplace. The clock is armed at
        // equip with try_emplace so that re-querying cannot reset it mid-window
        // -- but once MFO has actually cast, the window is spent and the next
        // one must start fresh.
        g_equipClock[a_actorID] = std::chrono::steady_clock::now();
    }

    float SecondsSinceEquip(RE::FormID a_actorID) {
        const auto it = g_equipClock.find(a_actorID);
        if (it == g_equipClock.end()) return 1.0e9f;
        return std::chrono::duration<float>(
                   std::chrono::steady_clock::now() - it->second).count();
    }

    void OnFollowerHit(RE::FormID a_actorID) {
        auto it = g_debt.find(a_actorID);
        if (it == g_debt.end() || !it->second.leftWasShield || !it->second.displacedLeft) return;

        auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_actorID);
        if (!actor) return;

        // SUSPENDED WHILE A LIVE HEAL CLAIM'S CAST IS PENDING ON THE LEFT HAND
        // (review round 2, marth's ruling: this restore is MFO automation, not a
        // gambit, so it may not undo the heal the gambit order chose). Remembered,
        // and Tick restores the shield right after the heal fires or the claim ends.
        if (ComposedCast::HealTakesLeft(actor)) {
            if (!it->second.hitDeferred)
                spdlog::info("[loadout] {:08X} took a hit -- shield restore DEFERRED: a live heal "
                             "claim holds the left hand until its heal fires or the claim ends",
                             a_actorID);
            it->second.hitDeferred = true;
            return;
        }

        if (EquipBack(actor, it->second.displacedLeft))
            spdlog::info("[loadout] {:08X} took a hit -- shield {}", a_actorID, RestoreVerb());
        it->second.hitDeferred = false;
        it->second.displacedLeft = nullptr;
        it->second.leftWasShield = false;
    }

    void Tick() {
        // The clock outlives the debt. A follower who displaced nothing settles
        // immediately, so without this their clock keeps its last timestamp into
        // the NEXT fight -- Prepare returns AlreadyReady, try_emplace no-ops on
        // the stale entry, held is already past the grace, and MFO casts with
        // ZERO window for their AI. That is the one-shot bug again, per episode
        // instead of per session. Combat ending is the honest scope.
        if (!g_equipClock.empty()) {
            std::vector<RE::FormID> expired;
            for (const auto& [id, t] : g_equipClock) {
                auto* a = RE::TESForm::LookupByID<RE::Actor>(id);
                if (!a || !APMFBridge::InCombat(a)) expired.push_back(id);   // a Harbinger substrate is not combat (v26)
            }
            for (const auto id : expired) g_equipClock.erase(id);
        }

        if (g_debt.empty()) return;
        const auto now  = std::chrono::steady_clock::now();
        const float hold = Config::g_twoHandedDebounce.load();

        // COLLECT, THEN ACT. EquipObject dispatches engine events synchronously;
        // mutating g_debt from inside its own iteration is the shape INVARIANTS
        // #2 exists to forbid (MEO's use-after-free).
        std::vector<RE::FormID> restoreAll;
        std::vector<RE::FormID> shieldBack;   // deferred hits, due now

        std::vector<RE::FormID> settled;

        for (auto& [id, debt] : g_debt) {
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
            if (!actor) continue;

            // THE DEBT MAY ALREADY BE PAID. Skyrim's combat AI re-evaluates
            // equipment and will happily take its own shield back mid-fight,
            // displacing MFO's spell. If we keep the entry open, the "already
            // owe this follower gear" guard turns every later Prepare into a
            // Debounce -- a sword-and-board healer heals ONCE PER FIGHT.
            if (debt.displacedLeft && actor->GetEquippedObject(true) == debt.displacedLeft) {
                debt.displacedLeft = nullptr;
                debt.leftWasShield = false;
            }
            if (debt.stowedWeapon && actor->GetEquippedObject(false) == debt.stowedWeapon) {
                debt.stowedWeapon = nullptr;
            }
            if (!debt.displacedLeft && !debt.stowedWeapon) {
                settled.push_back(id);    // MINOR: do not keep empty entries alive
                continue;
            }

            // SUSPENSION (review round 2, marth's ruling): while a live heal claim's
            // cast is pending on the left hand, neither give-back below undoes it.
            // Combat end is NOT suspended (the backstop further down): the claim
            // does not outlive combat, and the honest deadline stays honest.
            const bool healHolds = APMFBridge::InCombat(actor) && ComposedCast::HealTakesLeft(actor);
            if (healHolds || (debt.healWeapon && (APMFBridge::GetHealCastSpell(id, APMFBridge::kApmfHandLeft) != 0 ||
                                                  Actuation::HealRestreamGap(id))))
                debt.healSeenAt = now;
            // A heal claim stood within kHealQuietS: not yet (in combat only; combat end is the backstop below).
            const bool healQuiet = !APMFBridge::InCombat(actor) || debt.healSeenAt == std::chrono::steady_clock::time_point{} ||
                                   std::chrono::duration<float>(now - debt.healSeenAt).count() >= kHealQuietS;

            // A hit that arrived during the suspension: restore the shield now that
            // the heal has fired or the claim has ended.
            if (debt.hitDeferred && !healHolds) {
                debt.hitDeferred = false;
                if (debt.displacedLeft && debt.leftWasShield) shieldBack.push_back(id);
            }

            // Two-hander comes back once the cast has had time to happen.
            if (debt.stowedWeapon &&
                std::chrono::duration<float>(now - debt.stowedAt).count() >= hold) {
                if (healHolds) {
                    if (!debt.giveBackDeferredLogged) {
                        debt.giveBackDeferredLogged = true;
                        spdlog::info("[loadout] {:08X} two-hander give-back DEFERRED: a live heal "
                                     "claim holds the left hand until its heal fires or the claim ends",
                                     id);
                    }
                    continue;
                }
                if (!healQuiet) {
                    if (!debt.quietDeferredLogged) {
                        debt.quietDeferredLogged = true;
                        spdlog::info("[loadout] {:08X} two-hander give-back DEFERRED: a heal claim held the left hand "
                                     "within the last {:.0f} s (another heal may re-claim it at once)", id, kHealQuietS);
                    }
                    continue;
                }
                restoreAll.push_back(id);
                continue;
            }

            // A WEAPON a left heal claim displaced (MFO-B227) comes back as soon as no heal claim
            // stands on the left (the re-stream gap counts as standing), not only at combat end.
            if (debt.displacedLeft && debt.healWeapon && !debt.leftWasShield &&
                APMFBridge::GetHealCastSpell(id, APMFBridge::kApmfHandLeft) == 0 &&
                !Actuation::HealRestreamGap(id) && healQuiet) {
                restoreAll.push_back(id);
                continue;
            }

            // THE SHIELD BACKSTOP. §4.5b defers the shield to the moment they
            // are hit, because that is when it matters -- but §4.5b's FIRST
            // invariant is that MFO restores what it displaced, and a follower
            // who is never hit again would otherwise be permanently benched.
            // Combat ending is the honest deadline.
            // Keyed on PARTY combat, not this follower's own flag (it flaps mid-fight: the 2026-10-13 deck
            // shield restore at 11:45:23 landed in a live fight).
            if (debt.displacedLeft && !Scheduler::PartyCombat()) {
                restoreAll.push_back(id);
            }
        }

        // Erase the clock alongside the debt. Leaving it behind is what made
        // the AI's window a one-shot: a follower who displaced nothing settles
        // immediately, the clock survives with its original timestamp, and
        // every later cast sees a huge elapsed time and skips the grace.
        for (const auto id : settled) { g_debt.erase(id); g_equipClock.erase(id); }

        for (const auto id : shieldBack) {
            auto it = g_debt.find(id);   // re-found: an equip above may have dispatched events
            if (it == g_debt.end() || !it->second.displacedLeft || !it->second.leftWasShield) continue;
            if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(id)) {
                if (EquipBack(actor, it->second.displacedLeft))
                    spdlog::info("[loadout] {:08X} shield {} (the hit was deferred while a heal "
                                 "claim held the left hand)", id, RestoreVerb());
            }
            it->second.displacedLeft = nullptr;
            it->second.leftWasShield = false;
        }

        for (const auto id : restoreAll) {
            if (const int n = RestoreOne(id); n > 0) {
                spdlog::info("[loadout] {:08X} {} {} displaced item(s)", id,
                             Actuation::WeighingEquips() ? "placement asked for" : "restored", n);
            }
        }
    }

    void Restore(RE::FormID a_actorID) {
        // Take our spell back before they leave -- the hit sink and every other
        // restore trigger is gated on them still being ours (#55).
        if (const auto sp = g_mfoSpell.find(a_actorID); sp != g_mfoSpell.end()) {
            if (auto* a = RE::TESForm::LookupByID<RE::Actor>(a_actorID)) {
                if (auto* s2 = RE::TESForm::LookupByID<RE::SpellItem>(sp->second);
                    s2 && a->GetEquippedObject(true) == s2) {
                    EngineOps::DeselectSpell(a, s2);
                }
            }
            g_mfoSpell.erase(sp);
        }
        if (const auto sp = g_mfoSpellRight.find(a_actorID); sp != g_mfoSpellRight.end()) {
            if (auto* a = RE::TESForm::LookupByID<RE::Actor>(a_actorID)) {
                if (auto* s2 = RE::TESForm::LookupByID<RE::SpellItem>(sp->second);
                    s2 && a->GetEquippedObject(false) == s2 && a->GetEquippedObject(true) != s2) {
                    EngineOps::DeselectSpell(a, s2);
                }
            }
            g_mfoSpellRight.erase(sp);
        }
        g_coolUntil.erase(a_actorID);
        if (const int n = RestoreOne(a_actorID, /*a_direct*/ true); n > 0) {   // W1: he leaves MFO, nothing declares for him
            spdlog::info("[loadout] {:08X} left the party -- restored {} item(s)", a_actorID, n);
        }
    }

    void Reconcile() {
        // LOAD-TIME RECONCILIATION. The ledger is deliberately NOT in the
        // co-save (#16: it describes live engine state, and a persisted entry
        // could re-equip gear the player has since sold). But "not persisted"
        // must not quietly become "not restored": a save taken mid-cast records
        // MFO's spell in the follower's hand and their shield in the pack.
        //
        // So rebuild the obligation from live state instead of storing it. Any
        // tracked follower holding a spell that one of THEIR OWN gambits names
        // is holding MFO's choice; unequip it and let their AI take its own
        // gear back.
        int fixed = 0;
        // F2 (review of ca0465c9): the shield give-back below reads the left hand AFTER the deselect, so it needs the deselect to
        // have RUN, not been posted. kPostLoadGame is on the main thread and MainThread knows that thread before the first frame
        // (the engine's own record, read at kDataLoaded). Off it, the deselect is posted and the shield check is SKIPPED with
        // an ERROR (it would read the spell still in the hand and decide nothing): said, never guessed.
        const bool inPlace = MainThread::EngineWritesAllowed();
        if (!inPlace)
            spdlog::error("[loadout] reconcile is not on the main thread: spell deselects are posted and the shield give-back is skipped");
        for (const auto& h : Followers::g_active) {
            auto* a = h.get().get();
            if (!a) continue;
            auto* left = a->GetEquippedObject(true);
            auto* spell = left ? left->As<RE::SpellItem>() : nullptr;
            if (!spell) continue;

            const auto rec = g_followers.find(a->GetFormID());
            if (rec == g_followers.end()) continue;

            bool ours = false;
            for (const auto& g : rec->second.combat()) {
                if (g.actionParamForm == spell->GetFormID()) { ours = true; break; }
            }
            if (!ours) continue;

            // DeselectSpell, NOT UnequipObject: a hand-held spell is
            // *selected*, not inventory-equipped, so UnequipObject looks up an
            // InventoryEntryData that does not exist and silently does nothing
            // -- while the log claims success. This is the call Papyrus's
            // UnequipSpell makes.
            EngineOps::DeselectSpell(a, spell);
            ++fixed;

            // MAJOR: removing the spell is only half the obligation. The ledger
            // died with the revert, so this is the ONLY restore agent left for
            // a save taken mid-cast -- and vanilla follower AI is notoriously
            // bad at re-equipping a player-given shield. Put it back ourselves.
            // Bounded and safe: we only reach here because MFO's own spell was
            // provably in that hand, and we only touch what is still in their
            // inventory, so nothing sold can be re-equipped (#16).
            if (inPlace && !a->GetEquippedObject(true)) {   // F2: read after the deselect ran in place (above)
                RE::TESObjectARMO* shield = nullptr;
                for (auto& [obj, data] : InvSnap::Items(a)) {   // INVARIANTS #84 (map order, as the filtered GetInventory gave)
                    auto* armo = obj ? obj->As<RE::TESObjectARMO>() : nullptr;
                    if (armo && armo->IsShield() && data.first > 0) { shield = armo; break; }
                }
                if (shield) {
                    if (EquipBack(a, shield))
                        spdlog::info("[loadout] reconciled {:08X} {} -- spell removed, shield {}",
                                     a->GetFormID(), a->GetName(), RestoreVerb());
                    continue;
                }
            }
            spdlog::info("[loadout] reconciled {:08X} {} -- removed a spell matching one of their "
                         "own gambits (assumed MFO's, from a save taken mid-cast)",
                         a->GetFormID(), a->GetName());
        }
        if (fixed == 0) spdlog::info("[loadout] reconcile: nothing to undo");
    }

    void ClearTransientState() {
        g_debt.clear(); g_lastStow.clear(); g_equipClock.clear();
        g_coolUntil.clear(); g_mfoSpell.clear(); g_mfoSpellRight.clear();
    }

    int PendingRestores() {
        int n = 0;
        for (const auto& [id, debt] : g_debt) {
            if (debt.stowedWeapon || debt.displacedLeft) ++n;
        }
        return n;
    }

    bool OwesLeft(RE::FormID a_actorID) {
        const auto it = g_debt.find(a_actorID);
        return it != g_debt.end() && it->second.displacedLeft != nullptr;
    }

}
