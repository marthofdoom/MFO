// logistics/Upkeep.cpp -- out-of-combat UPKEEP the tick calls into: potions (the
// classifier and counts), torch, weapon hand-back and shed,
// the looting/trading flags, the combat and dismissal lifecycle hooks, and the
// g_stockGear co-save accessors (CopyStockGear / LoadStockRecord / ClearStockGear).
// Split out of the old native/Logistics*.cpp by the wave-2 subsystem-folder split
// (2026-09-25): a pure move, proven function by function with tools/splitcheck.
#include "PCH.h"
#include "Logistics.h"
#include "Logistics_internal.h"
#include "GemRules.h"   // the split modules' shared substrate
#include "Evaluator.h"
#include "Runtime.h"   // G1: Runtime::Known(), the exact-build gate
#include "Vocabulary.h"
#include "Config.h"
#include "cast/Actuation.h"   // cast-in-logistics: reuse the combat cast path (Fire)
#include "CasterConsent.h"  // ClassifySpell: beneficial-vs-hostile OOC cast routing
#include "apmf/APMFBridge.h"   // IsHealCastActive: label the OOC concentration log (F1/F4 fix)
#include "ComposedCast.h"  // HeldOffBy: an Applied that was a HOLD, not a delivery (amendment (b))
#include "Loadout.h"       // LeftHandSlot: the left-hand heal equip names its slot
#include "Lotd.h"          // LOTD awareness: the deposit trip's lifecycle edges (feat/mfo-lotd)
#include "Errand.h"        // town errands: ClearTransientState on revert
#include "Storage.h"       // off-class storage: ClearTransientState on revert
#include "PotionFx.h"      // feat/buff-potions: ClearBuffDrinks
#include <algorithm>      // std::sort/std::min/std::erase_if (healing stock cap)
#include <cmath>          // std::sin/cos/sqrt for the view cone
#include <unordered_set>  // keepWeapons: best-of-each-class protection set
#include <array>          // P7: fixed-size per-slot travel-intent table
#include <cctype>         // std::tolower: keyword-name school match (v1.0.31)
#include <utility>        // std::pair: the school-name keyword table (v1.0.31)
#include <string_view>    // #coinfix: editorID string match on an item's own keywords
#include "Confidence.h"   // the confidence leash (core tenet)
#include "Packages.h"     // Option A: LootTravelFill / LootTravelClear
#include "Forms.h"        // g_travelPackage / g_lootQuest (WALK diagnostic)
#include "Probe.h"        // Probe::CrosshairTarget (the QuickLoot-aware claim signal)
#include "ItemCatalog.h"  // load-order item catalog: potion class + never-loot exclusions
#include "MEOBridge.h"    // MEO gem transfer on gear swap (#17) + WornUid
#include "Papyrus.h"      // route 2b acquire probe: VM-dispatched ObjectReference.Activate
#include "MainThread.h"   // the pump (§0.37): live-vendor reads MUST run on the main thread
#include "Sightline.h"    // LoS + line-of-fire gate on the OOC hostile-FF direct fallback
#include "Followers.h"    // #62 on-load beast-head sweep iterates g_active (main thread)
#include "Diagnostics.h"  // SEV-1: PumpTickGate/CurrentPumpEpoch to drain the loot-waiver sink
#include <functional>     // #62 self-reposting on-load sweep closure
#include <memory>         // std::shared_ptr for that closure
#include "TradeBridge.h"  // #21 econ bridge: MFO_Trade Papyrus round-trip (Phase 0 self-test)
#include <mutex>          // #69: g_stockMx -- g_stockGear is a real cross-thread map (worker + co-save)

namespace MFO::Logistics {

    // ── public: pure reads used by the evaluator ────────────────────────────

    // NEVER a restorative (marth 2026-10-18): a potion carrying ANY Hostile or Detrimental effect
    // (Requiem Skooma's 1,000,000-point Health DamageValueMod flagged Hostile|Detrimental) is a drug, not
    // a restore. Mirrors the Synthesis patcher's Catalog.cs:290 rule; applies to drinking AND looting
    // (also the catch-all IsDrinkablePotion in LootTake.cpp).
    bool PotionIsDrug(const RE::AlchemyItem* a_potion) {
        if (!a_potion) return false;
        for (const auto* e : a_potion->effects) {
            const auto* mgef = e ? e->baseEffect : nullptr;
            if (mgef && (mgef->IsHostile() || mgef->IsDetrimental())) return true;
        }
        return false;
    }

    RE::ActorValue PotionRestores(RE::AlchemyItem* a_potion) {
        if (!a_potion || a_potion->IsPoison()) return RE::ActorValue::kNone;
        if (PotionIsDrug(a_potion)) return RE::ActorValue::kNone;
        // FOOD is an AlchemyItem with a Restore-Health/Stamina effect, so the
        // archetype gate below would pass it. §4.8.2 is potions ONLY -- exclude
        // food or the follower vacuums city food barrels and counts apples as
        // health potions.
        if (a_potion->IsFood()) return RE::ActorValue::kNone;

        // CATALOG FIRST. The MFO.Synthesis patcher already classified this potion
        // from its real effect record (beneficial, non-recover, on a resource) --
        // Requiem-proof, where the archetype heuristic below misreads a reworked
        // potion as kNone (marth: "5 health potions, won't drink"). A catalog hit
        // is authoritative; a miss falls through to the heuristic so MFO still
        // works with no patcher run.
        if (auto av = Catalog::PotionRestores(a_potion->GetFormID()); av != RE::ActorValue::kNone)
            return av;

        // The COSTLIEST effect is the potion's dominant purpose. Classify by
        // ARCHETYPE, not by name and not by the effect's AV alone: only
        // kValueModifier / kDualValueModifier are real resource restores
        // (fortify is kPeakValueModifier, cure is its own archetype), which is
        // the portable classifier from MRO's Requiem note (DESIGN §3.3).
        const auto* eff  = a_potion->GetCostliestEffectItem();
        auto*       mgef = eff ? eff->baseEffect : nullptr;
        if (!mgef) return RE::ActorValue::kNone;

        const auto arch = mgef->data.archetype;
        if (arch != RE::EffectArchetypes::ArchetypeID::kValueModifier &&
            arch != RE::EffectArchetypes::ArchetypeID::kDualValueModifier) {
            return RE::ActorValue::kNone;
        }
        return mgef->data.primaryAV;
    }

    float PotionMagnitude(RE::AlchemyItem* a_potion) {
        if (!a_potion) return 0.0f;
        const auto want = PotionRestores(a_potion);   // catalog-authoritative type
        if (want == RE::ActorValue::kNone) return 0.0f;
        // Largest magnitude among the potion's restore effects on that resource.
        // Same archetype gate as PotionRestores (value modifiers only, so fortify
        // and cure never count), so the number belongs to the resource the potion
        // is classified under.
        float best = 0.0f;
        for (const auto* e : a_potion->effects) {
            const auto* mgef = e ? e->baseEffect : nullptr;
            if (!mgef) continue;
            const auto arch = mgef->data.archetype;
            if (arch != RE::EffectArchetypes::ArchetypeID::kValueModifier &&
                arch != RE::EffectArchetypes::ArchetypeID::kDualValueModifier) continue;
            if (mgef->data.primaryAV != want) continue;
            const float mag = e->GetMagnitude();
            if (mag > best) best = mag;
        }
        return best;
    }

    bool AmmoIsBolt(RE::TESAmmo* a_ammo) {
        if (!a_ammo) return false;   // defense-in-depth: every current caller null-guards,
                                     // but a future one shouldn't CTD on GetFormID() here
        switch (Catalog::AmmoKind(a_ammo->GetFormID())) {
        case Catalog::Ammo::kArrow: return false;
        case Catalog::Ammo::kBolt:  return true;
        // NOT TESAmmo::IsBolt() (field 2026-09-26): the fork's out-of-line IsBolt reads the
        // DIRECT `data` member, which on our SE+AE+VR build is the header's #else layout
        // (0xB0, inside TESWeightForm) instead of 0x110 -- the "flags" it tested were the
        // low byte of the weight float, so with no patcher catalog bow users bought and
        // looted bolts. GetRuntimeData() relocates to the real DATA (0x110 SE/AE, 0x100 VR).
        default:                    return a_ammo->GetRuntimeData().data.flags.none(RE::AMMO_DATA::Flag::kNonBolt);
        }
    }

    float PotionLootFloor() {
        return Config::g_minPotionMag.load() > 0
                   ? static_cast<float>(Config::g_minPotionMag.load())
                   : g_autoPotionFloor;
    }

    void ComputeWeakPotionFloor() {
        g_autoPotionFloor = 0.0f;
        auto* dh = RE::TESDataHandler::GetSingleton();
        if (!dh) return;
        std::vector<float> mags;
        for (auto* alc : dh->GetFormArray<RE::AlchemyItem>()) {
            if (!alc || alc->IsPoison() || alc->IsFood()) continue;
            if (PotionRestores(alc) == RE::ActorValue::kNone) continue;   // restore potions only
            if (const float m = PotionMagnitude(alc); m > 0.0f) mags.push_back(m);
        }
        if (mags.size() < 2) {
            spdlog::info("[potfloor] {} restore potion(s) in load order -- no low-power floor", mags.size());
            return;
        }
        std::sort(mags.begin(), mags.end());
        // Tier boundary: a magnitude beyond 1.25x the weakest tier's floor starts a
        // new tier; the SECOND tier's floor is the low-power cutoff (the weakest tier
        // sits below it). Relative, so it adapts to the list's own potion scale.
        const float t1 = mags.front();
        for (float m : mags) if (m > t1 * 1.25f) { g_autoPotionFloor = m; break; }
        std::string ladder; float last = -1.0f;   // distinct-ish tiers, for tuning transparency
        for (float m : mags)
            if (last < 0.0f || m > last * 1.25f) { ladder += std::to_string(static_cast<int>(m + 0.5f)); ladder += ' '; last = m; }
        spdlog::info("[potfloor] restore-potion tiers: {}| auto low-power floor = {:.0f} "
                     "(restore potions below this are ignored; iMinPotionMag overrides)",
                     ladder, g_autoPotionFloor);
    }

    int CountPotions(RE::Actor* a_follower, RE::ActorValue a_which) {
        if (!a_follower) return 0;
        int n = 0;
        for (auto& [obj, data] : InvSnap::Items(a_follower)) {
            if (!obj || data.first <= 0) continue;
            auto* alc = obj->As<RE::AlchemyItem>();
            if (alc && PotionRestores(alc) == a_which) n += data.first;
        }
        return n;
    }

    // ARROWS the follower carries -- no bow gate; the "arrows below N" gambit
    // decides whether that matters. Bolts are a separate count/gambit.
    int ArrowCount(RE::Actor* a_follower) { return AmmoCount(a_follower, false); }
    int BoltCount(RE::Actor* a_follower)  { return AmmoCount(a_follower, true);  }

    static std::unordered_set<RE::FormID> g_torchRefusedLogged;   // MFO-B134 once-per-streak latch (worker-serial)

    // STANDING TORCH DECLARATION (feat/mfo-torch-ch17, marth 2026-10-20: "engine actions belong in Harbinger").
    // With the equip authority supported the torch rule makes NO EquipObject (EquipTorch below stays out): at
    // EVERY declaration build (RefreshEquipDeclaration, worker) TorchDeclaredFor reads the torch rule's CONDITION
    // straight off his logistics table -- not "the lap reached its action", so an excursion, a higher rule's action
    // or the round-robin cannot starve it (review D) -- and declares the carried Light with Light|Left owned while
    // it holds. Harbinger's equip pass puts it in hand and its torch seat keeps it there; with no rule Light is
    // unowned and the engine manages light normally. Worker-serial (both callers run on the logistics worker).
    // The map holds ONLY a standing declaration (presence = the start line was logged, the stop line is owed).
    struct TorchRule {
        RE::FormID                            light = 0;
        std::chrono::steady_clock::time_point built{};   // the last build that declared it
    };
    static std::unordered_map<RE::FormID, TorchRule> g_torchRule;
    // A standing declaration whose follower's builds stopped (the service road does not run in his own combat or
    // on a CannotAct / retreat / engage lap): the combat road re-sends it (TorchDeclarationDue). The service lap
    // is ~1 s (kLogisticsInterval), so 3 laps without a build is a stale one.
    static constexpr auto kTorchBuildStale = std::chrono::seconds(3);

    // The engine's own torch updater (RE 1.6.1170 UpdateTorch 39948, branch A) UNEQUIPS the torch while the actor is
    // sitting / sleeping (sitSleepState), has an ExtraInteraction, or has a furnitureIdle: marth, "stowing while
    // seated is fine", so a declaration there would fight it. furnitureIdle is read per runtime (ENGINE_NOTES §0.52):
    // the updater itself does `mov rax,[proc+8]` (AIProcess::middleHigh) then `cmp qword ptr [rax+0x228],0` on
    //   1.6.1170: UpdateTorch 0x713A80 (the compare at 0x713AB9)   1.5.97: 0x6801D0 (0x680209)   1.7.104: 0x7265C0 (0x7265F9).
    // Any other build keeps the three other signals.
    static_assert(offsetof(RE::AIProcess, middleHigh) == 0x8, "AIProcess::middleHigh moved: re-verify TorchSeatedReason");
    static_assert(offsetof(RE::MiddleHighProcessData, furnitureIdle) == 0x228, "furnitureIdle moved: re-verify TorchSeatedReason");
    static bool FurnitureIdleVerified() {
        if (Runtime::IsVerifiedAE1_6() || Runtime::IsVerified1_5_97() || Runtime::IsVerified1_7_104()) return true;
        static std::atomic_bool noted{ false };
        if (!noted.exchange(true))
            spdlog::warn("[equip-auth] torch: furnitureIdle is NOT read on runtime {} (verified on 1.6.1170, 1.6.1179, 1.5.97 and 1.7.104 only): "
                         "the seated check uses sit/sleep state, furniture and interaction only",
                         REL::Module::get().version().string("."));
        return false;
    }
    static const char* TorchSeatedReason(RE::Actor* a_follower) {
        if (a_follower->AsActorState()->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal) return "seated or sleeping";
        if (a_follower->GetOccupiedFurniture()) return "in furniture";
        if (a_follower->extraList.HasType(RE::ExtraDataType::kInteraction)) return "in an interaction";
        if (FurnitureIdleVerified()) {
            auto* proc = a_follower->GetActorRuntimeData().currentProcess;
            if (proc && proc->middleHigh && proc->middleHigh->furnitureIdle) return "in a furniture idle";
        }
        return nullptr;
    }

    // Does an enabled act.equip_torch rule's CONDITION hold right now? Evaluate() is a pure read that returns the
    // first matching rule at or after `start`, so asking from the rule's own index and getting that index back is
    // exactly "its condition holds".
    static bool TorchRuleHolds(RE::Actor* a_follower, const FollowerState& a_state) {
        if (!Config::g_logistics.load()) return false;
        const auto& list = a_state.logistics();
        for (int i = 0; i < static_cast<int>(list.size()); ++i) {
            if (!list[i].enabled || list[i].actionOpcode != Vocab::kActEquipTorch) continue;
            if (Eval::Evaluate(a_follower, a_state, Table::Logistics, i).rank == i) return true;
        }
        return false;
    }

    // Called by RefreshEquipDeclaration on every build. Returns the Light to declare (0 = none) and logs ONE line
    // per start / stop transition (not per tick). a_leftFree = no hold, cast or placement owns the left hand.
    RE::FormID TorchDeclaredFor(RE::Actor* a_follower, const FollowerState& a_state, bool a_leftFree) {
        const RE::FormID fid = a_follower->GetFormID();
        // IN COMBAT: never (the engine's updater returns on IsInCombat too, and the whole-fight Light|Left claim
        // would refuse his bow / two-hander / shield -- review A).
        const char* stop = a_follower->IsInCombat() ? "in combat" : TorchSeatedReason(a_follower);
        if (!stop && !a_leftFree) stop = "left hand held by a hold, cast or placement";
        if (!stop && !TorchRuleHolds(a_follower, a_state)) stop = "rule ended";
        RE::FormID light = 0;
        if (!stop) {
            if (auto* l = a_follower->GetEquippedObject(true); l && l->As<RE::TESObjectLIGH>())
                light = l->GetFormID();
            else
                for (auto& [obj, data] : InvSnap::Items(a_follower)) {
                    if (!obj || data.first <= 0) continue;
                    auto* lt = obj->As<RE::TESObjectLIGH>();
                    if (lt && lt->CanBeCarried()) { light = lt->GetFormID(); break; }
                }
            if (!light) stop = "no torch carried";
        }
        const auto it = g_torchRule.find(fid);
        if (stop) {
            if (it != g_torchRule.end()) {
                spdlog::info("[equip-auth] {:08X}: torch declaration STOPPED ({}) -- Light released", fid, stop);
                g_torchRule.erase(it);
            }
            return 0;
        }
        if (it == g_torchRule.end())
            spdlog::info("[equip-auth] {:08X}: torch declaration STARTED (rule holds) -- Light|Left owned, {:08X}",
                         fid, light);
        auto& r = g_torchRule[fid];
        r.light = light;
        r.built = std::chrono::steady_clock::now();
        return light;
    }
    // The combat road's push (cast/Equip.cpp ReconcileForcedWeapon, every in-combat lap): a standing torch
    // declaration of a follower who is now in combat, or whose builds stopped, needs one re-send so it ends.
    bool TorchDeclarationDue(RE::Actor* a_follower) {
        const auto it = g_torchRule.find(a_follower->GetFormID());
        if (it == g_torchRule.end()) return false;
        return a_follower->IsInCombat() ||
               std::chrono::steady_clock::now() - it->second.built > kTorchBuildStale;
    }
    void ForgetTorchRule(RE::FormID a_follower) {
        const auto it = g_torchRule.find(a_follower);
        if (it == g_torchRule.end()) return;
        spdlog::info("[equip-auth] {:08X}: torch declaration STOPPED (dismissed / reset)", a_follower);
        g_torchRule.erase(it);
    }
    void ClearTorchRules() { g_torchRule.clear(); }

    // Equip a carriable torch the follower holds (moved here from combat, #35 --
    // torch is upkeep; pair with "In an interior"/"At night"). No-op if a light is
    // already in hand or none is carried. APMF equip authority (ABI v9): a torch
    // competes for Light+Left, and Left is owned while a left or bow/two-hander
    // hold stands -- the equip would only draw an `External(MFO.dll) ...
    // verdict=deny` at APMF's seat, so it is skipped there (logged). Light itself
    // is never owned, so with no hold the torch goes on as without APMF.
    bool EquipTorch(RE::Actor* a_follower) {
        // HARBINGER PRESENT (marth 2026-10-20): NO EquipObject from MFO -- the rule is a standing ch.17
        // declaration read from the table at each build (TorchDeclaredFor above). A REFUSED claim (supported, none standing) still means MFO stays
        // out: no declaration, no direct equip, never a decline-fallback. Harbinger ABSENT: the legacy path below,
        // unchanged.
        if (APMFBridge::EquipAuthoritySupported()) {
            const RE::FormID fid = a_follower->GetFormID();
            if (!APMFBridge::IsEquipAuthorityClaimed(fid)) {
                if (g_torchRefusedLogged.insert(fid).second)
                    spdlog::info("[equip] {:08X}: torch skipped -- equip authority supported but no claim stands "
                                 "(MFO stays out)", fid);
                return false;
            }
            g_torchRefusedLogged.erase(fid);
            return false;   // MFO acts on nothing; the standing declaration (TorchDeclaredFor) carries the torch
        }
        if (auto* l = a_follower->GetEquippedObject(true); l && l->As<RE::TESObjectLIGH>())
            return false;
        // MFO-B134: a REFUSED claim (supported channel, no claim standing) means MFO stays out.
        // Logged ONCE per follower per refusal streak (worker-serial set; cleared when the claim
        // stands again and in ClearTransientState), not every service lap.
        {
            const RE::FormID fid = a_follower->GetFormID();
            if (APMFBridge::EquipAuthoritySupported() && !APMFBridge::IsEquipAuthorityClaimed(fid)) {
                if (g_torchRefusedLogged.insert(fid).second)
                    spdlog::info("[equip] {:08X}: torch skipped -- equip authority supported but no claim stands "
                                 "(MFO stays out)", fid);
                return false;
            }
            g_torchRefusedLogged.erase(fid);
        }
        for (auto& [obj, data] : InvSnap::Items(a_follower)) {
            if (!obj || data.first <= 0) continue;
            auto* light = obj->As<RE::TESObjectLIGH>();
            if (!light || !light->CanBeCarried()) continue;
            // #62 3D-RACE: the equip rebuilds biped 3D -- marshal it to the MAIN
            // THREAD like doEquip / HealExcludedWeapon, never on this job worker.
            // Capture FormIDs and re-resolve on the frame that runs.
            const RE::FormID folID   = a_follower->GetFormID();
            const RE::FormID lightID = light->GetFormID();
            // Any placement of MFO's OWN still waiting (either hand) is not reported as a foreign hold.
            if (Actuation::WeighingEquips() && Actuation::PlacementPending(a_follower->GetFormID())) return false;
            if (APMFBridge::EquipAuthorityOwns(a_follower->GetFormID(), APMF_API::kEquipCat_Left)) {
                // Rate-limited per follower (worker-serial); names what is ACTUALLY in the left hand.
                static std::unordered_map<RE::FormID, std::chrono::steady_clock::time_point> s_skipAt;
                const auto now = std::chrono::steady_clock::now();
                auto& at = s_skipAt[a_follower->GetFormID()];
                if (at == std::chrono::steady_clock::time_point{} || now - at >= std::chrono::seconds(10)) {
                    at = now;
                    auto* l = a_follower->GetEquippedObject(true);
                    spdlog::info("[equip] {:08X}: torch skipped -- the equip authority owns the left hand (a hold "
                                 "stands); left hand holds {}", a_follower->GetFormID(),
                                 l ? std::format("'{}' {:08X}", l->GetName() ? l->GetName() : "", l->GetFormID())
                                   : std::string("empty"));
                }
                return false;
            }
            // WEIGHTING W1 (marth 2026-10-12, "Direct equip is going. Harbinger has all the responsibility
            // now."): with Harbinger at ABI >= 22 the torch is a one-shot ch.17 placement (the declaration at
            // this service tick's tail carries it with Light owned; Harbinger's equip pass equips it).
            if (Actuation::WeighingEquips()) {
                Actuation::WantPlacement(folID, lightID, APMF_API::kEquipSlot_Left, "torch upkeep");
                return true;
            }
            auto doTorch = [folID, lightID]() {
                auto* mgr  = RE::ActorEquipManager::GetSingleton();
                auto* fol  = RE::TESForm::LookupByID<RE::Actor>(folID);
                auto* form = RE::TESForm::LookupByID(lightID);
                auto* item = form ? form->As<RE::TESBoundObject>() : nullptr;
                if (mgr && fol && item) mgr->EquipObject(fol, item);
            };
            if (MainThread::IsInstalled()) MainThread::Post(doTorch);
            else                           doTorch();   // VR: pump is a no-op, keep the direct path
            return true;
        }
        return false;
    }

    // HEAL: a follower wielding an EXCLUDED weapon renders it INVISIBLE -- MFO
    // wrongly looted a NON-PLAYABLE creature weapon (field: a Dwarven Sphere
    // Crossbow off an automaton corpse) before the catalog excluded that class. It
    // still FIRES, so combat looks fine, but there's no humanoid mesh. Swap it for
    // the follower's best carried PLAYABLE weapon (or just take it off if they carry
    // none). Fires on IsCreatureWeapon (works off the DLL alone -- curated set +
    // NonPlayable flag, no catalog needed) OR Catalog::IsExcluded (quest/unique,
    // needs the regenerated catalog). A no-op once healed, so it's safe to poll.
    void HealExcludedWeapon(RE::Actor* a_follower) {
        if (!RE::ActorEquipManager::GetSingleton()) return;   // (re-fetched on the main thread in doHeal)
        if (!InvSnap::Ready(a_follower)) return;   // INVARIANTS #84: nothing here is decided, confirmed or pruned on an unread pack (never inside a tick for a party member: the tick gate)
        for (int hand = 0; hand < 2; ++hand) {
            auto* eq  = a_follower->GetEquippedObject(hand == 1);   // false=right, true=left
            auto* bad = eq ? eq->As<RE::TESObjectWEAP>() : nullptr;
            if (!bad || (!Catalog::IsExcluded(bad->GetFormID()) && !IsCreatureWeapon(bad))) continue;
            // EQUIP-SELF-VIOLATIONS (marth 2026-10-13: "a claim binds its owner"): on the direct road a
            // replacement equipped into a hand the declaration OWNS is off-set and refused, and the evict below
            // would then leave the hand empty. Skip the heal while a hold owns that hand (retried next poll).
            if (!Actuation::WeighingEquips() &&
                APMFBridge::EquipAuthorityOwns(a_follower->GetFormID(),
                    hand == 1 ? static_cast<std::uint32_t>(APMF_API::kEquipCat_Left)
                              : static_cast<std::uint32_t>(APMF_API::kEquipCat_Right))) {
                spdlog::info("[heal] {:08X} excluded '{}' NOT healed -- the equip declaration owns that hand "
                             "(retried when the hold ends)", a_follower->GetFormID(),
                             bad->GetName() ? bad->GetName() : "?");
                continue;
            }
            RE::TESBoundObject* best    = nullptr;
            std::uint16_t       bestDmg = 0;
            for (auto& [obj, data] : InvSnap::Items(a_follower)) {
                if (!obj || data.first <= 0) continue;
                auto* w = obj->As<RE::TESObjectWEAP>();
                if (!w || Catalog::IsExcluded(obj->GetFormID()) || IsCreatureWeapon(w)) continue;
                if (WeaponClassOf(w->GetWeaponType()) == WepClass::Other) continue;  // no staff/creature
                if (w->GetAttackDamage() > bestDmg) { bestDmg = w->GetAttackDamage(); best = obj; }
            }
            // #62 3D-RACE: EquipObject/UnequipObject/RemoveItem all rebuild the
            // follower's biped 3D and MUST run on the MAIN THREAD, not this AddTask
            // job worker (§0.37 -- the invisible-head mechanism, same hop #62's
            // loot-equip doEquip uses). The whole tail is INTERDEPENDENT: the equip
            // auto-unequips the excluded weapon back into the pack, which the
            // RemoveItem below then has to find and evict -- so marshal it as ONE
            // unit. Capture FormIDs + the creature verdict (a pure read, safe now);
            // re-resolve on the frame that runs.
            //
            // CRITICAL (why the RemoveItem, not just an unequip): un-equipping alone
            // leaves the weapon in the pack, and the engine re-wields it as "best
            // weapon" within seconds (field-caught: same 'Dwarven Sphere Crossbow' re-healed 3 min
            // apart). So a CREATURE weapon (non-playable -- invisible/broken on the PLAYER too) is
            // DELETED; a QUEST-bound one is handed to the player (marth 2026-10-18); any other
            // catalog-excluded playable weapon is kept and unequipped once (above). Count the copies so
            // a stack leaves entirely.
            const bool       creature = IsCreatureWeapon(bad);
            // KEEP BUT NEVER WIELD (marth 2026-10-18 / 10-19, review of cae6bb4 SEV-2): a catalog-excluded,
            // NON-quest playable weapon (an artifact / unique) is neither handed over nor sold (Economy never
            // sells excluded items) -- it just must not be the one he wields.
            // MFO-B308 FIXED (Harbinger ABI v33): RefreshEquipDeclaration sends these weapons as the ch.17 claim's
            // per-item DENY list, so Harbinger itself takes a worn one off and refuses every engine equip of it on
            // him. While that deny stands (EquipItemDenied: sent, and Harbinger enforcing) this heal makes NO equip
            // op for it. A worn one that is still on means a source the user's sliders rank above MFO put it on,
            // and Harbinger lets that stand: MFO does not fight it either. Logged once per (follower, item).
            // INTERIM, kept only where the deny cannot run (Harbinger below ABI 33, observe-only, no claim yet):
            // it is unequipped ONCE per (follower, item) per session, and the engine may re-wield it (the old poll
            // re-ran this every ~5 s with a 3D rebuild each time, so it is not chased).
            if (!creature) {
                bool questBound = false;
                for (auto& [obj, data] : InvSnap::Items(a_follower))
                    if (obj == bad) { questBound = IsQuestObjectInstance(data.second.get()); break; }
                if (!questBound) {
                    const std::uint64_t key = (static_cast<std::uint64_t>(a_follower->GetFormID()) << 32) | bad->GetFormID();
                    if (APMFBridge::EquipItemDenied(a_follower->GetFormID(), bad->GetFormID())) {
                        static std::unordered_set<std::uint64_t> s_denyLogged;   // worker-only
                        if (s_denyLogged.insert(key).second)
                            spdlog::info("[heal] {:08X} excluded '{}' is on Harbinger's never-wield deny -- Harbinger takes "
                                         "it off and refuses it coming back (kept, never sold), no MFO equip op",
                                         a_follower->GetFormID(), bad->GetName() ? bad->GetName() : "?");
                        continue;
                    }
                    static std::unordered_set<std::uint64_t> s_healedOnce;   // worker-only
                    if (!s_healedOnce.insert(key).second)
                        continue;
                    spdlog::info("[heal] {:08X} excluded '{}' unequipped ONCE (kept, never sold; the engine may re-wield it -- "
                                 "Harbinger's never-wield deny is not in effect: ABI below 33, observe-only, or no "
                                 "declaration yet)", a_follower->GetFormID(), bad->GetName() ? bad->GetName() : "?");
                }
            }
            const RE::FormID folID    = a_follower->GetFormID();
            const RE::FormID bestID   = best ? best->GetFormID() : 0;
            const RE::FormID badID    = bad->GetFormID();
            // WEIGHTING W1 (marth 2026-10-12): with Harbinger at ABI >= 22 the replacement is NOT equipped here.
            // It is a one-shot ch.17 placement into the same hand (this service's declaration carries it); the
            // excluded weapon is only UNEQUIPPED and evicted below (an unequip and a RemoveItem, not an equip).
            const bool weighing = Actuation::WeighingEquips();
            if (weighing && best)
                Actuation::WantPlacement(folID, bestID, Actuation::PlacementSlotFor(best, hand == 1),
                                         "excluded-weapon heal: replacement");
            const bool leftHand = hand == 1;
            auto doHeal = [folID, bestID, badID, creature, weighing, leftHand]() {
                auto* eq      = RE::ActorEquipManager::GetSingleton();
                auto* fol     = RE::TESForm::LookupByID<RE::Actor>(folID);
                auto* badForm = RE::TESForm::LookupByID(badID);
                auto* badObj  = badForm ? badForm->As<RE::TESBoundObject>() : nullptr;
                if (!eq || !fol || !badObj) return;
                RE::TESBoundObject* bestObj = nullptr;
                if (bestID)
                    if (auto* f = RE::TESForm::LookupByID(bestID)) bestObj = f->As<RE::TESBoundObject>();
                if (bestObj && !weighing)   // auto-unequips the excluded one; a left-hand heal names the LEFT slot (slot-less targets Right)
                    eq->EquipObject(fol, bestObj, nullptr, 1, leftHand ? Loadout::LeftHandSlot() : nullptr);
                else                      eq->UnequipObject(fol, badObj);  // nothing real carried (or W1: Harbinger places the replacement) -- just take it off
                std::int32_t haveBad = 0;
                bool         quest   = false;
                for (auto& [obj, data] : InvSnap::Items(fol))
                    if (obj == badObj) { haveBad = data.first; quest = IsQuestObjectInstance(data.second.get()); break; }
                // MEO-aware: a socketed weapon never leaves him (GemRules): strip it, retry next pass.
                if (haveBad > 0 && GemRules::CheckRemovalLive(fol, badObj, "heal-evict", GemRules::Reason::Heal) == GemRules::Verdict::Held)
                    haveBad = 0;
                if (haveBad > 0) {
                    if (creature)
                        fol->RemoveItem(badObj, haveBad, RE::ITEM_REMOVE_REASON::kRemove,
                                        nullptr, nullptr);
                    else if (quest) {   // marth 2026-10-18: QUEST items are handed to the player ...
                        if (auto* player = RE::PlayerCharacter::GetSingleton())
                            fol->RemoveItem(badObj, haveBad, RE::ITEM_REMOVE_REASON::kStoreInContainer,
                                            nullptr, player);
                    }
                    // ... any other excluded playable weapon is only unequipped (above) and left for sale.
                }
                spdlog::info("[heal] {:08X} excluded '{}' -> {}, {} {}x", folID,
                             badObj->GetName() ? badObj->GetName() : "?",
                             bestObj ? (bestObj->GetName() ? bestObj->GetName() : "?") : "(bare hands)",
                             creature ? "DELETED" : quest ? "returned-to-player (quest)" : "unequipped (kept for sale)", haveBad);
            };
            if (MainThread::IsInstalled()) MainThread::Post(doHeal);
            else                           doHeal();   // VR: pump is a no-op, keep the direct path
            return;   // one hand per call
        }
    }

    // Engine DropObject for ONE instance at an exact world position + angle (GemRules returns a
    // stripped loose item where it lay). MAIN THREAD, exact builds only. The vfunc ABI (slot 0xCB,
    // sret pointer return) is the one proven in ShedOffRoleWeapon below -- read its long note;
    // the wrapper RE::Actor::DropObject must NOT be used. False = not dropped (logged by caller).
    bool DropObjectAt(RE::Actor* a_fol, RE::TESBoundObject* a_item, RE::ExtraDataList* a_xl,
                      const RE::NiPoint3& a_loc, const RE::NiPoint3& a_rot) {
        using DropObjectFn = RE::ObjectRefHandle* (*)(
            RE::Actor*, RE::ObjectRefHandle*, const RE::TESBoundObject*, RE::ExtraDataList*,
            std::int32_t, const RE::NiPoint3*, const RE::NiPoint3*);
        if (!a_fol || !a_item || !MainThread::IsInstalled() || !Runtime::Known()) return false;
        constexpr std::size_t slot = 0xCB;
        auto* vtbl = *reinterpret_cast<std::uintptr_t**>(a_fol);
        auto  fn   = reinterpret_cast<DropObjectFn>(vtbl[slot]);
        RE::ObjectRefHandle dropped;
        fn(a_fol, &dropped, a_item, a_xl, 1, &a_loc, &a_rot);
        return static_cast<bool>(dropped);
    }

    // OFF-ROLE WEAPON BOOKKEEPING (formerly "shed", marth 2026-10-18: no handing back, no dropping). Moves
    // NOTHING: an off-role weapon is sold (Economy.cpp + the role-gated keep set, SwapUp.cpp ComputeKeepSet).
    // This pass only keeps the Lotd kept-for-deposit set honest (the relics he carries off-role for the
    // museum trip, with the in-role weapons Lotd re-checks) and logs the fists verdict. The role set is the
    // SAME stable one LootEquipment loots by (ComputeWeaponRoles). Runs OUT of combat (post-battle dwell).
    bool ShedOffRoleWeapon(RE::Actor* a_follower, const FollowerState& a_state) {
        using WT = RE::WEAPON_TYPE;
        if (!InvSnap::Ready(a_follower)) return false;   // INVARIANTS #84: nothing here is decided, confirmed or pruned on an unread pack (never inside a tick for a party member: the tick gate) (the kept-for-deposit set is not cleared either)

        // MFO-B126 (review of 93613c4, SEV-3): the kept-for-deposit set is only as good
        // as THIS pass. Clear it first, so every early return below (the post-battle
        // dwell, no role) leaves it empty; the full walk re-notes it at its end.
        Lotd::NoteKeptForDeposit(a_follower->GetFormID(), {}, {});

        // POST-BATTLE GATE (the field fix): only shed AFTER a fight, never during
        // one. The Scheduler runs this path out of PARTY combat, and ALSO for a
        // follower whose own IsInCombat() reads false inside a party fight (the
        // own-OOC road, fix/mfo-party-combat-gate 2026-09-21: the combat table
        // ran first and took no action). IsInCombat() FLAPS false mid-fight (a
        // moment of LoS loss / a disengage) and the follower gets serviced
        // through the lull -- which used to drop a looted off-role weapon
        // MID-FIGHT (field: a 2h follower handed the player a looted 1h mace
        // during a combat lull). So require a STABLE out-of-combat window:
        // NoteInCombat stamps g_lastCombatSeen from the Scheduler's PARTY-combat
        // branch on every party-combat service, own flag or not, and we bail
        // until kShedPostBattleDwell has passed since that stamp. A one-frame
        // flap re-stamps the instant combat resumes, so the dwell can never
        // mature inside a lull or inside a party fight -- only once the battle
        // has genuinely ended. Worker-only
        // read, no lock (same BSJobs tick as the stamp, #4). No entry at all ->
        // never fought this session -> shed freely (e.g. a freshly recruited
        // follower carrying off-role gear).
        if (auto it = g_lastCombatSeen.find(a_follower->GetFormID());
            it != g_lastCombatSeen.end() && Clock::now() - it->second < kShedPostBattleDwell)
            return false;

        // #69: the SAME stable role signal LootEquipment loots/keeps against
        // (ComputeWeaponRoles, kept in sync by construction) -- never the
        // momentarily-wielded weapon. A follower who carries both a melee and
        // a ranged weapon keeps BOTH roles regardless of which is drawn right
        // now, so this can no longer shed what loot just decided to keep.
        const WeaponRoles roles = ComputeWeaponRoles(a_follower, a_state);

        // MAGIC LOADOUT (v1.0.29): the mage's one-hand BACKUP is IN-ROLE. A
        // magic user (>= 1 enabled cast gambit -- the SAME gambit-driven test
        // the loot side uses, keep in sync) keeps his sidearm even though no
        // equip-melee gambit authors a melee role for him; without this, a
        // caster who ALSO has a ranged role would shed the dagger the loot
        // pass just fetched, corpse after corpse (loot->shed thrash). A pure
        // caster never reaches the shed at all (the no-role early-return
        // below), so this only matters for the mixed roles.
        int castGambits = 0;
        if (Config::g_magicLoadout.load()) TargetMagicSchool(a_state, castGambits);
        const bool magicUser   = castGambits > 0;
        const bool daggersOnly = Config::g_mageDaggersOnly.load();

        const WepClass meleeRole    = roles.melee;
        const bool     doRanged     = roles.doRanged;
        const bool     wantCrossbow = roles.wantCrossbow;
        if (meleeRole == WepClass::Other && !doRanged) return false;   // no role -> not ours to judge

        // FISTS (marth: "they can hold them, but they shouldn't be valid for
        // fighting, unless progression is installed AND unarmed perks are
        // selected via progression"). The engine's Unarmed pseudo-weapon (0x1F4,
        // WEAPON_TYPE kHandToHandMelee -> WepClass::Other) sits in EVERY actor's
        // inventory. It used to fall through inRole as `true`, so fists alone
        // satisfied the never-disarm guard below and the shed dropped a
        // follower's ONLY real weapon (LoreRim, 2026-09-12: Cosnach, two-handed
        // by skill, sole weapon an Iron Mace -> DROPPED -> fought bare-handed).
        // Now fists are in-role ONLY when the Progression add-on's catalog is
        // built AND this follower has empty-hand-conditioned perk ranks in
        // MFO's OWN allocation record (StyleVotes::unarmed -- never HasPerk, so
        // a natively perked but unenrolled follower still keeps his weapon).
        // Read through the worker-side mirror (StyleVotesFor, Logistics_Loot.cpp:
        // the last main-thread tally, no perk walk on this thread); until the
        // first tally lands the vote is 0 -> fists not valid -> the safe default.
        const auto votes = StyleVotesFor(a_follower);
        const bool progression = Progression::Get().built;
        const bool fistsValid  = progression && votes.unarmed > 0;

        auto inRole = [&](const RE::TESObjectWEAP* w) {
            const WepClass wc = WeaponClassOf(w->GetWeaponType());
            // The magic user's sidearm class is always his to keep (v1.0.29).
            if (magicUser && wc == WepClass::OneHand &&
                (!daggersOnly || w->GetWeaponType() == WT::kOneHandDagger)) return true;
            if (wc == WepClass::OneHand || wc == WepClass::TwoHand) return wc == meleeRole;
            if (wc == WepClass::Ranged) {
                if (!doRanged) return false;
                return RangedInFamily(w, wantCrossbow);
            }
            // Fists/other: never a shed target (the loop below only counts or
            // skips), but in-role -- i.e. able to satisfy the never-disarm
            // guard -- only under marth's rule above.
            return fistsValid;
        };
        auto socketed = [](const InvSnap::Entry* e) {
            if (!e) return false;
            for (const auto& c : e->copies)
                if (c.hasUid && c.uid != 0) return true;
            return false;
        };

        const auto [silverBest, silverOneHand] = TrackedSilver(a_follower, a_state);   // never shed (86e3p2gp9)
        bool haveOffRole = false; int inRoleWeapons = 0;
        std::vector<RE::FormID> keptForDeposit;   // MFO-B126: handed to Lotd after the walk
        std::vector<RE::FormID> inRoleBases;      // ... with the in-role weapons Lotd re-checks at ship time
        std::vector<RE::FormID> keptUnworn;       // ... and the kept relics seen UNWORN (round 3: AI-equip proof)
        for (auto& [obj, data] : InvSnap::Items(a_follower)) {
            if (!obj || data.first <= 0) continue;
            auto* w = obj->As<RE::TESObjectWEAP>();
            if (!w || w->IsStaff()) continue;
            if (inRole(w)) { ++inRoleWeapons; inRoleBases.push_back(obj->GetFormID()); continue; }
            // LAUNCHERS GO TO THE SALE PATH ONLY (marth 2026-10-18: off-role weapons are SOLD): an off-role
            // bow/crossbow is never dropped or handed over here (Economy.cpp offRoleLauncher sells it).
            if (WeaponClassOf(w->GetWeaponType()) == WepClass::Ranged) continue;
            // Fists that are NOT valid for fighting are still never shed: the
            // Unarmed record is the engine's, not a weapon anyone can drop.
            if (WeaponClassOf(w->GetWeaponType()) == WepClass::Other) continue;
            if (IsCreatureWeapon(w) || Catalog::IsExcluded(obj->GetFormID())) continue;
            // #69: never shed the follower's OWN gear, snapshotted at first
            // management (the Gauldurbow fix) -- an off-role signature weapon
            // stays in the pack, not handed to the player.
            if (IsStockGear(a_follower->GetFormID(), obj->GetFormID())) continue;
            // THE SILVER SLOT (ClickUp 86e3p2gp9): the tracked silver weapon is his whatever his role.
            if (obj == silverBest || obj == silverOneHand) continue;
            if (!Config::g_lootSpecialItems.load() && socketed(data.second.get())) continue;
            // LOTD: a relic he carries for the museum's deposit trip is deposited, not
            // handed to the player (only when the trip can actually happen).
            if (Lotd::KeepForDeposit(a_follower, a_state, obj)) {
                keptForDeposit.push_back(obj->GetFormID());
                // Seen UNWORN: at least one instance of the base is not worn.
                const auto* e = data.second.get();
                const bool anyWorn = e && e->IsWorn();
                if (!anyWorn || data.first > 1) keptUnworn.push_back(obj->GetFormID());
                continue;
            }
            haveOffRole = true;   // an off-role weapon is carried (the sale path takes it)
        }
        // MFO-B126: the kept relics ship even if his AI has since equipped one -- but
        // only with an in-role weapon left (the never-disarm guard below, same count;
        // Lotd re-checks that one of these in-role weapons is still carried at ship time).
        if (inRoleWeapons > 0)
            Lotd::NoteKeptForDeposit(a_follower->GetFormID(), std::move(keptForDeposit), std::move(inRoleBases),
                                     std::move(keptUnworn));
        if (!haveOffRole) return false;   // nothing off-role in the pack
        // The fists verdict is what decides the never-disarm guard when the only
        // other "weapon" is the Unarmed record, so log it where it matters --
        // with a shed candidate in hand -- once per CHANGE per follower.
        {
            const std::uint32_t packed = (fistsValid ? 1u : 0u) | (progression ? 2u : 0u) |
                                         (static_cast<std::uint32_t>(std::max(votes.unarmed, 0)) << 2);
            auto& last = g_shedFistsLogged[a_follower->GetFormID()];
            if (last != packed + 1u) {   // +1: an absent entry (0) never matches a real verdict
                last = packed + 1u;
                spdlog::info("[shed] {:08X}: fists {} (progression={}, unarmed perks={})",
                             a_follower->GetFormID(), fistsValid ? "valid" : "not valid",
                             progression ? "y" : "n", votes.unarmed);
            }
        }
        // NOTHING MOVES (marth 2026-10-18: "We dont do handing or dropping anymore. It's selling, or perhaps
        // inter follower trading/bartering"): an off-role weapon leaves the follower only through the sale
        // path (Economy.cpp, with ComputeKeepSet's role-gated keep set in SwapUp.cpp). What stays here is
        // the Lotd deposit bookkeeping above and the fists log. Inter-follower trading is a possible FUTURE
        // road; it is not built.
        return false;
    }

    // HUD activity glyphs -- see Logistics.h. Worker-domain reads only.
    bool IsLooting(RE::FormID a_id) {
        return SlotOf(a_id) != nullptr;
    }
    bool IsTrading(RE::FormID a_id) {
        auto it = g_econTrade.find(a_id);
        return it != g_econTrade.end() && Clock::now() < it->second;
    }

    // [L] glyph reliability fix (marth 2026-09-06, replaces the IsLooting proxy
    // for the board's "Looting" signal): stamp g_justLooted at the THREE call
    // sites in this file that observe a CONFIRMED acquisition -- LootNearby's own
    // true return (arm's-reach, no excursion), the loose-item Activate readback's
    // inventory delta, and StripCorpse's `moved` -- never at the travel-slot
    // claim (SlotOf/IsLooting), which is neither necessary (arm's-reach loot
    // never claims a slot) nor sufficient (a slot is held the whole walk-there,
    // and an arrival that finds "nothing to take" still held one) for a real
    // pickup.
    //
    // Window sizing (#9 -- a floor, not a guessed expiry): the board snapshot
    // that reads this (PublishSnapshot) drains on this same worker in the
    // Scheduler's round-robin, so a given follower is only revisited every
    // ~partySize * kPumpMs(133ms) -- the same cadence math APMFBridge/
    // Actuation_Direct already use for their suppress windows. The stamp must
    // outlive that gap or a fast pickup between two of THIS follower's own
    // snapshot drains would never be seen lit.
    void MarkJustLooted(RE::FormID a_id, Clock::time_point a_now) {
        const float partySize = static_cast<float>(Followers::g_active.size() + 1);   // + player
        const float windowSec = std::max(1.0f, 0.133f * partySize + 0.5f);
        g_justLooted[a_id] = a_now + std::chrono::milliseconds(
                                          static_cast<long long>(windowSec * 1000.0f));
    }
    bool JustLooted(RE::FormID a_id) {
        auto it = g_justLooted.find(a_id);
        return it != g_justLooted.end() && Clock::now() < it->second;
    }
    // [L] while WALKING (marth 2026-09-23): lit while the follower holds a live
    // loot leg (Walking phase) AND his current package really is a travel
    // package -- the same engine read the service's onTravelNow/legEngaged uses.
    // A dispatched leg the engine has not adopted yet (still on his follow
    // package) reads false. Live read each snapshot, so no window is needed:
    // a walk lasts seconds, far past the round-robin revisit gap.
    bool WalkingLootLeg(RE::Actor* a_follower) {
        if (!a_follower) return false;
        const auto* tr = SlotOf(a_follower->GetFormID());
        return tr && tr->phase == TravelPhase::Walking &&
               Forms::IsTravelPackage(a_follower->GetCurrentPackage());
    }

    // Stamp "seen in combat" for the post-battle shed gate. Called from the
    // Scheduler's in-combat branch, once per in-combat follower per tick, on the
    // SAME BSJobs worker that ServiceFollower/ShedOffRoleWeapon read it on -- so
    // g_lastCombatSeen needs no lock (#4). Cheap: one map write.
    void NoteInCombat(RE::FormID a_id) {
        g_lastCombatSeen[a_id] = Clock::now();
        GateReadmitSweep(g_lastCombatSeen[a_id]);   // R1: the gate sweep's player-pass sample is fed on every party-combat lap too (same worker; cheap with no gates)
    }

    void ClearTransientState() {
        g_nextTick.clear();
        ClearEquipDeclarations();   // APMF equip authority: the last-sent sets -- the claims themselves
                                    // go in APMFBridge::ClearTransientState (kPreLoadGame); the first
                                    // service after the load re-claims and re-declares from scratch
        g_lastCombatSeen.clear();   // post-battle shed dwell -- save-scoped, live-session only
        g_torchRefusedLogged.clear();   // MFO-B134 torch refusal latch -- re-log after a load
        ClearTorchRules();              // standing torch declaration stamps -- live-session only
        g_shedFistsLogged.clear();  // the shed's logged fists verdict -- re-log after a load
        g_claim.clear();
        g_lastLootSource = 0;
        g_drinkUntil.clear();
        ClearBuffDrinks();      // feat/buff-potions: the per-potion drink gates (logistics/PotionFx.cpp) -- live-session only
        g_logiCastUntil.clear();   // OOC cast pacing window -- save-scoped (#6, FF-reuse)
        g_playerLooted.clear();
        g_econScan.clear();   // #21 econ cadence clocks -- save-scoped (Fable audit #7)
        g_econTrade.clear();
        g_econPair.clear();
        g_justLooted.clear();   // [L] glyph stamp -- save-scoped, live-session only
        // Drop any in-flight travel intent and release the engine alias so a
        // revert/load never leaves a follower latched (#55).
        for (int i = 0; i < Packages::kMaxLootSlots; ++i) {
            if (g_travelSlots[i].active) Packages::LootTravelClear("revert", nullptr, i);
            g_travelSlots[i] = TravelIntent{};
        }
        g_travelFailed.clear();
        g_travelUnreach.clear();
        g_stallStrikes.clear();
        g_farArrivals.clear();
        g_grabGrow.clear();   // grown-grab radii are per-session verdicts
        ClearUnreachableLog();   // LootReach: logged-once unreachable set
        ClearGates();         // loot M1: GATED records are per-session skips
        ClearStuckAtOrigin(); // stuck-at-origin evidence + cooldown are per-session
        g_actorDefer.clear(); // loot M1: actor-block reorder records
        g_lastBlock.clear();  // 11-17g: previous-block ground memory is per-session
        g_idleCycles.clear();
        g_lastBlocklistReassess = {};
        TheftGate::ClearCorpseBars();   // L1: party-wide guard bars are per-session verdicts
        TheftGate::ClearHostileDeaths();   // L1 review SEV-3: hostile deaths are per-session too (fail closed after a load)
        TheftGate::ClearTransfers();   // corpse takes queued to the main thread (INVARIANTS #83): MainThread::Clear dropped their drain
        Lockpick::Clear();    // LP-M1: pick jobs, verdicts and their Harbinger holds are per-session
        Lotd::ClearTransientState();   // LOTD: the deposit trip + its claims, the needs cache, the ledger
        Errand::ClearTransientState(); // town errands: the records + their Harbinger claims
        Town::ClearTransientState();   // town redo T1: the usage / accrual ledger is session state (a load starts cold: the floors)
        Storage::ClearTransientState(); // off-class storage: want lists, moves in flight, cadences (the 'STOR' table is ClearRecord's)
    }

    void ReleaseTravelOnCombat(RE::Actor* a_follower) {
        if (!a_follower) return;
        Lockpick::Abort(a_follower->GetFormID(), "combat");   // LP-M1: never hold him still into a fight
        Lotd::EndDeposit(a_follower->GetFormID(), "combat");   // LOTD: a deposit trip yields to combat too
        const int slot = SlotIndexOf(a_follower->GetFormID());
        if (slot >= 0) {
            // EVICT him from the loot alias and re-evaluate NOW so the combat
            // table / his own AI takes over this tick, not on the engine's slow
            // pass. The corpse is not "failed" -- he can finish it after the
            // fight -- so no LRU mark.
            Packages::LootTravelClear("combat", a_follower, slot);
            g_travelSlots[slot] = TravelIntent{};
        }
    }

    void OnFollowerAbsent(RE::FormID a_id) {
        Lockpick::Abort(a_id, "unloaded");
        Packages::LootTravelEvictIf(a_id);
        if (const int slot = SlotIndexOf(a_id); slot >= 0)
            g_travelSlots[slot] = TravelIntent{};
        Lotd::EndDeposit(a_id, "unloaded");
    }

    void OnFollowerRemoved(RE::FormID a_id) {
        // APMF EQUIP AUTHORITY: the standing claim ends with MFO's management of
        // him -- dismissal AND the T#78 MFO-OFF edge both arrive here through
        // Followers::ReleaseHeldState. APMF hands the worn set back to the engine
        // (nothing is unequipped); the change detector goes with it so a re-recruit
        // declares from scratch. Idempotent (no claim -> no-op, no log).
        APMFBridge::ReleaseEquipAuthority(a_id);
        ForgetEquipDeclaration(a_id);
        ForgetTorchRule(a_id);
        APMFBridge::ReleaseEquipPreference(a_id, "dismissed / MFO off");   // ch.26 (weighting W1): same road
        Actuation::ForgetPlacements(a_id);   // ch.17 one-shot placements still waiting (cast/EquipWeigh.cpp)
        Lockpick::Abort(a_id, "dismissed");   // LP-M1: release his pick hold, if any
        // A follower dismissed DURING an excursion may still hold alias 0 (Clear
        // hasn't run). With his framework claim gone, MFO's static-60 claim is his
        // sole one -- he'd walk to the stale corpse and re-latch every load.
        // LootTravelEvictIf no-ops unless a_id is the current holder; between
        // excursions the slot holds the player, so this is normally a no-op.
        Packages::LootTravelEvictIf(a_id);
        // Forget the live intent too, if he was the active traveller (his slot).
        if (const int slot = SlotIndexOf(a_id); slot >= 0)
            g_travelSlots[slot] = TravelIntent{};
        Lotd::EndDeposit(a_id, "dismissed");   // LOTD: his deposit trip (if any) and its claims
        Town::Forget(a_id);   // town redo T1 (review F11): his usage ledger (a re-recruit starts cold, the floors)
    }

    // ── #69: co-save companions for g_stockGear ─────────────────────────────
    // Locked accessors so Serialization.cpp never reaches into the anonymous
    // namespace's map directly -- the same hand-off shape every other module's
    // co-save side uses.

    std::unordered_map<RE::FormID, std::unordered_set<RE::FormID>> CopyStockGear() {
        std::scoped_lock lk(g_stockMx);
        return g_stockGear;   // copied out UNDER the lock; SaveCallback writes the copy lock-free
    }

    void LoadStockRecord(RE::FormID a_followerID, std::unordered_set<RE::FormID> a_set) {
        std::scoped_lock lk(g_stockMx);
        g_stockGear[a_followerID] = std::move(a_set);
    }

    void ClearStockGear() {
        std::scoped_lock lk(g_stockMx);
        g_stockGear.clear();
    }

    void ForgetStockGear(RE::FormID a_followerID) {
        std::size_t n = 0;
        {
            std::scoped_lock lk(g_stockMx);
            if (const auto it = g_stockGear.find(a_followerID); it != g_stockGear.end()) {
                n = it->second.size();
                g_stockGear.erase(it);
            }
        }
        spdlog::info("[stock] {:08X}: stock-gear snapshot forgotten ({} item(s), roster removal)", a_followerID, n);
    }

}
