#pragma once
#include "PCH.h"
#include <array>
#include "State.h"
#include "InvSnapshot.h"   // InvSnap::Entry in the public signatures (INVARIANTS #84)
#include <unordered_set>   // T#69: stock-gear sets (CopyStockGear/LoadStockRecord)
#include <functional>      // ForEachLoadedRef callbacks (std::function is not in the PCH)

// The logistics table's actuation. DESIGN.md §4.8.
//
// A follower's SECOND gambit table (State::logistics() == tables[1]) governs
// upkeep -- drinking potions, looting arrows/potions/gear -- and runs on the
// OUT-OF-COMBAT idle tick. §4.8: the combat and logistics tables NEVER
// interleave, so the Scheduler runs this exactly when the follower is not in
// combat, one action per tick.
//
// TWO KINDS of thing live here:
//   * PURE READS used by the evaluator to answer the supply conditions
//     (CountPotions, ArrowCount, PotionRestores). No mutation.
//   * ACTUATION (ServiceFollower and the sink) that mutates the world, main
//     thread only, behind bLogistics.
//
// TRANSIENT-STATE DISCIPLINE (like Loadout): every map here describes live
// engine or session state, is main-thread-only, takes no lock, and is cleared
// on revert (ClearTransientState). None of it is serialized -- the loot LRU is
// deliberately not persisted (#22h: worst case after a load is one more delay
// on an already-picked corpse, not worth a growing save record).

namespace MFO::Logistics {

    // ── THE base-class resolver (marth 2026-10-01, logistics/ClassResolve.cpp) ──
    // The follower's class, 1 Melee / 2 Ranged / 3 Mage: combatClassOverride when
    // the player picked one, else Auto RESOLVED by one weighted vote over the
    // gambit table (weighted highest), the highest combat skill and the NPC's
    // engine class skill weights. Never returns 0. The ONLY Auto resolver: a new
    // consumer that needs the class calls this, never a second rule. Reads
    // a_state (g_followers contents), so it runs on the worker / main pump domain
    // (#4). Off-worker callers read Followers::ResolvedClassFast instead.
    std::uint8_t ResolveBaseClass(RE::Actor* a_actor, const FollowerState& a_state);

    // C2b: THE effective class pick, 0 Auto / 1 Melee / 2 Ranged / 3 Mage. Classes ON for this follower (class add-on Active() and
    // a class equipped): his equipped class's root T1 (Dragonborn per ruling Q60, see ClassResolve.cpp). Otherwise the raw
    // combatClassOverride, so classes-OFF and add-on-absent are unchanged. EVERY reader of the pick goes through this; only the
    // Board's Gambit-tab dropdown edits and shows the RAW value. Any thread (takes the Classes g_mx leaf lock). a_fid 0 = raw.
    std::uint8_t EffectiveClassPick(RE::FormID a_fid, const FollowerState& a_state);
    // C2b / Q59: true when a class is equipped (add-on Active(), Dragonborn EXCLUDED: he stays situational like Auto), so the class
    // owns the weapon roles and an equip_melee / equip_ranged gambit adds none on top (Gear.cpp ComputeWeaponRoles). false for classes OFF.
    bool ClassLocksRoles(RE::FormID a_fid);

    // ── pure reads (the evaluator's supply conditions) ──────────────────────

    // Which resource a potion RESTORES, or kNone if it is not a plain H/S/M
    // restorative. Classified by MGEF ARCHETYPE (kValueModifier /
    // kDualValueModifier) on the costliest effect, never by name or by the
    // effect's target actor-value alone -- the portable classifier from MRO's
    // Requiem note (DESIGN §3.3/§4.8.2). Poisons and fortify/cure potions
    // return kNone by construction. Reads only the POTION, no actor.
    RE::ActorValue PotionRestores(RE::AlchemyItem* a_potion);
    bool PotionIsDrug(const RE::AlchemyItem* a_potion);   // any Hostile/Detrimental effect: never a restorative, never looted as a potion

    // The dominant restore MAGNITUDE of a_potion, in the same resource
    // PotionRestores classifies it under (the largest-magnitude value-modifier
    // effect on that AV). 0 for non-restore potions. Used to rank health potions
    // strongest-first for the loot stock cap -- a relative measure, so a list
    // that restores 50 flat and one that restores 5/sec both order correctly.
    float PotionMagnitude(RE::AlchemyItem* a_potion);

    // TOWN PHASE 2 R7 (logistics/ErrandRest.cpp): the worth of a FOOD item, judged from its real MGEF effects like a potion
    // (R0-10): 0 = not worth stocking (not food, or any detrimental / hostile effect). Pure form reads, any thread (PlanBuy's VM thread).
    float FoodWorth(const RE::AlchemyItem* a_food);

    // Derive the "low power" potion cutoff from the load order (the weakest restore
    // tier). Call once at kDataLoaded, after the data handler is ready. Feeds the
    // auto floor LootPotions uses when iMinPotionMag is 0. Logs the tier ladder.
    void ComputeWeakPotionFloor();

    // The effective low-power potion floor a restore potion must meet to be looted
    // OR bought (iMinPotionMag if set, else the auto floor). Shared so the economy
    // buy side applies the same "ignore low power" rule as looting.
    float PotionLootFloor();

    // Arrow vs bolt, catalog-first with a GetRuntimeData() kNonBolt fallback (runtime
    // TESAmmo::IsBolt() reads the wrong layout offset). Shared so the buy side
    // classifies uncatalogued ammo too.
    bool AmmoIsBolt(RE::TESAmmo* a_ammo);
    // THE SWAP-UP RULE (logistics/SwapUp.cpp): a SPECIAL round -- its projectile
    // carries an explosion (elemental arrows, exploding bolts) -- is outside the
    // damage ladder, so the buy side's ammo swap-up never buys it as an upgrade.
    // Pure form read (VM-thread safe).
    bool AmmoIsSpecialBase(const RE::TESAmmo* a_ammo);

    // ── #21 economy GEAR/TOME buy helpers (reuse the loot judge on the VM side) ──
    // The economy buy plan (TradeBridge::PlanBuy) runs on the Papyrus/VM thread
    // and must classify the vendor's ACTUAL stock. These wrap the loot judge's
    // weapon-class / mage-apparel / spell-school logic so PlanBuy reuses it rather
    // than re-deriving it (and so the buy and loot sides can never disagree). All
    // are pure form-DATA reads -- no actor, no 3D -- safe on any thread.

    // WepClass of a weapon type as an int, matching the buy thresholds passed in
    // TradeBridge::BuyThresholds::meleeClass: 0=OneHand 1=TwoHand 2=Ranged 3=Other.
    int WeaponBuyClass(RE::WEAPON_TYPE a_type);

    // The loot judge's melee WeaponScore for a candidate: base attack damage times
    // the perk-style bias when the weapon's kind is in a_preferKinds
    // (Progression::WeaponKind bits, from BuyThresholds::preferKinds). Pure form
    // read (keywords + weapon type). a_preferKinds == 0 -> the plain damage.
    // a_perkKind = WeaponRoles::perkKind (BuyThresholds::perkKind): what his perks do to each kind's damage (1dfcuabd2pk; all 1.0 = none).
    float WeaponBuyScore(RE::TESObjectWEAP* a_weap, int a_preferKinds, const std::array<float, 9>& a_perkKind);

    // Revert/reload: drop the perk-style mirror (worker-read copies of
    // Progression::TallyStyleVotes + their MainThread::Post in-flight latches).
    // Called from Serialization::ResetAllState AFTER StopPump + MainThread::Clear:
    // a latch left set after Clear dropped its closure would freeze that
    // follower's votes for the process lifetime (Fable F4 on 4a62688).
    void ClearStyleMirror();

    // The magic-school BIT INDEX of a spell (its costliest effect's Magic Skill),
    // 0..4 in the fixed order Alteration/Conjuration/Destruction/Illusion/
    // Restoration, or -1 for a non-school (or unreadable) spell. The economy tome
    // buy tests this bit against BuyThresholds::eligibleSchools.
    int SpellSchoolBit(RE::SpellItem* a_spell);

    // The LOGICAL mage dress-up slot a candidate occupies, or -1 if it is not a
    // dress-up slot: 0 head (hat/hood/circlet), 1 body (robe), 2 hands (gloves),
    // 3 feet (shoes/boots), 4 ring, 5 amulet. For mages, jewelry counts as apparel
    // (marth). Shared by the buy planner and the worker-side owned baseline.
    int MageClothingSlot(RE::TESObjectARMO* a_armo);

    // The LOGICAL rated-armor slot for the per-slot armor buy baseline (and the
    // sell keepArmor set): 0 head, 1 body, 2 hands, 3 feet, 4 shield, or -1 if it
    // covers none of those. Shared by BuildBuyThresholds + PlanBuy so a warrior can
    // buy a helmet/boots for bare slots even with a good chestpiece.
    int ArmorBuySlot(RE::TESObjectARMO* a_armo);

    // "WEAR HELMETS" (ClickUp 86e3phy41, marth 2026-10-12). A HELMET is an ARMO carrying the keyword
    // ArmorHelmet (rated helmets) or ClothingHead (hats, hoods) -- marth 2026-10-20. Circlets, wigs,
    // hair-slot accessories and anything without those keywords are NOT helmets, whatever their slots.
    bool IsHelmetPiece(RE::TESObjectARMO* a_armo);
    // Does this follower wear head pieces? His board override (FollowerState::helmetOverride: 1 Wear,
    // 2 Never) wins; 0 (Default) or no record = the MCM bWearHelmets. OFF gates loot, buy (town errands
    // included), MFO's wear choice, and the ch.17 declaration (a helmet is never declared; MFO does not
    // unequip one). Carried helmets stay in the bag (keep set + the sell loop's worn force-sell).
    // Worker (reads the follower's state).
    bool WearsHelmets(const FollowerState* a_state);

    // Rank a candidate vendor ARMO as mage apparel/jewelry. Returns false unless it
    // is buyable (rating-0 clothing/jewelry, not villain-coded unless a_allowVillain,
    // i.e. a necromancer follower). On true, fills a comparable (out_tier, out_metric)
    // the caller sorts per slot (higher tier first, then higher metric):
    //   a_schoolPrimary == false (bMageApparelStrictSchool off, the default, MEO or not): VALUE-driven -- tier is
    //     always 0, metric = gold value. Gems transfer on swap, so the most expensive
    //     piece is safe.
    //   a_schoolPrimary == true  (bMageApparelStrictSchool on): SCHOOL-
    //     enchant primary -- tier 2 fortifies one of the follower's top-2 schools
    //     (a_top2Mask), tier 1 is plain (no school fortify -- still fills a slot),
    //     tier 0 fortifies an off-school (ranked lowest). metric = value (+ matching
    //     fortify magnitude for tier 2), so a cheap school robe beats a pricey
    //     wrong-school one.
    bool MageApparelBuyKey(RE::TESObjectARMO* a_armo, std::uint8_t a_top2Mask,
                           bool a_schoolPrimary, bool a_allowVillain,
                           int& out_tier, std::int32_t& out_metric);

    // Count of H/S/M restore potions of a_which resource in a_follower's OWN
    // inventory (#14 -- the named follower, never the player). Walks the
    // inventory, so it is a ~1 s logistics-tick read, not a combat one.
    int CountPotions(RE::Actor* a_follower, RE::ActorValue a_which);

    // How many arrows/bolts a_follower carries matching their EQUIPPED bow or
    // crossbow. Returns -1 when no bow/crossbow is equipped, so the "out of
    // arrows" rule reads as N/A rather than true (a melee follower is never
    // "out of arrows"). Reads the named follower only.
    int ArrowCount(RE::Actor* a_follower);
    int BoltCount(RE::Actor* a_follower);

    // ── actuation ───────────────────────────────────────────────────────────

    // Run one out-of-combat logistics tick for a_follower: cadence-gated
    // internally (~1 s, §4.8's idle rate -- NOT the 133 ms combat deadline),
    // then evaluate the logistics table and fire at most one action. No-op and
    // cheap when bLogistics is off or the follower is not yet due. Main thread
    // only; a_state is the follower's live record.
    void ServiceFollower(RE::Actor* a_follower, const FollowerState& a_state);

    // HUD ACTIVITY GLYPHS (the board's [C][L][T] strip + the Followers-tab status
    // word). All read worker-owned state (g_travelSlots / g_econTrade /
    // g_justLooted), so the ONLY safe caller is the board snapshot drain, which
    // runs on the same task worker as ServiceFollower (#4) -- never call these
    // off that domain.
    //   IsLooting: the follower currently holds a loot-travel excursion slot
    //     (APMF-routed or legacy alias -- g_travelSlots tracks both). Kept for
    //     other callers; NOT used for the board's "Looting" signal any more --
    //     it's a travel-slot proxy, true the whole walk-there and even on an
    //     arrival that finds nothing, and false for arm's-reach loot that never
    //     claims a slot at all.
    //   JustLooted: the board's real "Looting" source. True for a short window
    //     (sized off the round-robin cadence, #9) after one of the three
    //     CONFIRMED-acquisition points in Logistics.cpp actually moved an item --
    //     never at the travel-slot claim. See MarkJustLooted (Logistics.cpp).
    //   WalkingLootLeg: true while the follower holds a live loot leg in its
    //     Walking phase AND GetCurrentPackage() is a recognised travel package
    //     (Forms::IsTravelPackage). Dispatched-but-not-adopted reads false. The
    //     board lights [L] on WalkingLootLeg OR JustLooted.
    //   IsTrading: the follower dispatched a vendor trade within the last 8 s
    //     (the g_econTrade settle window). A placeholder signal for the richer
    //     town-update trade/errand excursions to come.
    bool IsLooting(RE::FormID a_id);
    bool JustLooted(RE::FormID a_id);
    bool WalkingLootLeg(RE::Actor* a_follower);
    bool IsTrading(RE::FormID a_id);

    // Drink the best restore potion of a_which the follower carries, if any and
    // not on cooldown (~the potion's own duration, per resource). Returns true
    // if a potion was consumed. Exposed so the COMBAT dispatcher (Actuation) can
    // run drink gambits in combat, through the exact same cooldown-gated path as
    // the out-of-combat logistics table. Main thread.
    bool DrinkPotion(RE::Actor* a_follower, RE::ActorValue a_which);

    // The player-looted WAIVER sink (#22h). A TESContainerChangedEvent filtered
    // to items entering the player collapses the first-dibs delay on the ref
    // they came from. Registered once at kDataLoaded, after form resolution.
    void RegisterSinks();

    // Batch A 86e3haxqx (logistics/PickupSound.cpp): the call-site seat that makes the pickup sound of
    // an MFO-caused follower pickup positional at the follower. PLUGIN LOAD only (it patches engine code
    // before any game thread runs); exact builds; a refused row leaves the engine sound as it is.
    namespace PickupSound {
        void Install();
    }

    // #62 ON-LOAD beast-head sweep: rebuild each beast-race teammate's 3D once on
    // load so a save comes up with heads already reattached (no trade/loot needed).
    // Main-thread, self-retrying, gated on bBeastHeadFix. Call at kPostLoadGame.
    void SweepBeastHeadsOnLoad();

    // Save-scoped: the cadence clocks and the two loot LRUs. RevertCallback
    // clears them -- they describe a live session, and a stale entry keyed by
    // FormID would apply the previous save's timers to this one.
    void ClearTransientState();

    // Called from the Scheduler's COMBAT branch, per in-combat follower. If this
    // follower is the active loot traveller, END the excursion immediately so he
    // fights instead of looting -- ServiceFollower (which holds the other combat
    // check) is skipped for in-combat followers, so a long batch would otherwise
    // keep him claimed at priority 60 straight through the fight. No-op otherwise.
    void ReleaseTravelOnCombat(RE::Actor* a_follower);

    // Called from the Scheduler's COMBAT branch, once per in-combat follower per
    // tick. Stamps the follower's "last seen in combat" time -- the post-battle
    // gate ShedOffRoleWeapon reads so it drops off-role weapons only AFTER a fight
    // ends, never during a mid-fight IsInCombat() lull (the field mace-hand-off).
    // Worker-only, no lock: same BSJobs tick as the shed that reads it (#4).
    void NoteInCombat(RE::FormID a_id);

    // Called from the roster-removal (dismissal) path. If a_id was mid travel-
    // to-loot, EVICT them from the loot alias: a dismissed follower can't be
    // freed by dropping quest priority (nothing reclaims him) and the alias fill
    // is save-serialized, so it would re-latch on every future load. Safe to
    // call for any id -- a no-op unless a_id is the active traveller.
    void OnFollowerRemoved(RE::FormID a_id);
    // Claim-through-load: the movement-steering half of OnFollowerRemoved ONLY (loot alias + slot, deposit trip,
    // pick hold) -- NO equip-authority release, no declaration forget. Worker.
    void OnFollowerAbsent(RE::FormID a_id);

    // ── T#69: co-save companions for g_stockGear ──────────────────────────────
    // A follower's OWN weapon/armor gear, snapshotted the first time MFO
    // manages them (ServiceFollower's EnsureStockSnapshot) and never touched
    // by ShedOffRoleWeapon again (the Gauldurbow fix). This map is a REAL
    // cross-thread structure -- written by the logistics worker, read/written
    // by the co-save callbacks on the main thread -- so every accessor locks
    // internally; none of these may be called while already holding a lock
    // this module owns.

    // A lock-taken COPY of the whole map, for SaveCallback to write the
    // kRecStock record from without holding the lock across file/engine calls.
    std::unordered_map<RE::FormID, std::unordered_set<RE::FormID>> CopyStockGear();

    // Repopulate one follower's stock set on LoadCallback (mirrors how the
    // FLWR loader hands resolved data to other modules). Overwrites any
    // existing entry for a_followerID.
    void LoadStockRecord(RE::FormID a_followerID, std::unordered_set<RE::FormID> a_set);

    // RevertCallback: drop every snapshot. The next LoadCallback (if any)
    // repopulates from that save's kRecStock record; a main-menu revert with
    // no load leaves the map empty, same as every other save-scoped map.
    void ClearStockGear();

    // Roster removal (ClickUp 86e3eewaf): drop ONE follower's stock set, so the next
    // 'MSTK' write omits him and a later re-recruit snapshots his gear afresh (presence
    // in the map is what "already snapshotted" means). Locks internally; any thread.
    void ForgetStockGear(RE::FormID a_followerID);

    // ── THE SILVER WEAPON (ClickUp 86e3p2gp9, logistics/Silver.cpp; full doc there) ──
    // Unholy = what the load order's silver bonuses hit: the LIVE SilverPerk's target-tab
    // conditions OR the LIVE silver-enchantment effect's conditions, interpreted (HasKeyword /
    // GetIsRace / GetInFaction), fallback undead / vampire / werewolf. Pure reads after a
    // one-time build: safe on any thread, including inside the combat group's read lock.
    bool IsUnholy(RE::Actor* a_actor);
    // Build the silver / Unholy rule tables now (kDataLoaded, main thread) and log them. Every
    // reader above also builds on first use (std::call_once), so this only moves the one-time
    // form lookups and log lines out of the combat group's lock and into the startup log.
    void PrimeSilverRules();
    // A weapon carrying a keyword the SilverPerk's weapon tab tests (fallback WeapMaterialSilver)
    // or the silver enchantment effect. Pure form read, any thread.
    bool IsSilverWeapon(const RE::TESObjectWEAP* a_weap);
    // ... and usable by the silver gambit: melee (no bow / crossbow / staff / fists), playable.
    bool IsSilverMeleeWeapon(const RE::TESObjectWEAP* a_weap);
    // The follower's best owned silver melee weapon by the loot judge's WeaponScore (a_state
    // null -> plain damage); a_oneHandOnly -> one-handers only. Inventory walk: worker / main pump.
    RE::TESObjectWEAP* BestSilverWeapon(RE::Actor* a_follower, const FollowerState* a_state, bool a_oneHandOnly);
    // THE TRACKED SLOT: {best silver melee, best one-handed silver} for a follower whose combat
    // table holds an act.equip_silver rule (enabled or not), else {null, null}. Never sold,
    // dropped or handed back (SwapUp keep set, ShedOffRoleWeapon). Not saved: recomputed.
    std::pair<RE::TESBoundObject*, RE::TESBoundObject*> TrackedSilver(RE::Actor* a_follower, const FollowerState& a_state);
    // RESTOCK: an ENABLED act.equip_silver rule and no silver melee weapon owned (loot / buy one).
    // (an owned TWO-handed silver weapon does not count when SilverNeedsOneHand.)
    bool WantsSilverWeapon(RE::Actor* a_follower, const FollowerState& a_state);
    // The off-hand is in use for him (WeaponRoles::offHand != 0: a shield or a second weapon by perks,
    // or a caster's spell hand): the restock (loot / buy) takes ONE-handed silver weapons only.
    bool SilverNeedsOneHand(RE::Actor* a_follower, const FollowerState& a_state);

    // ── SILVER AMMO (marth 2026-10-12: "for bows/crossbows it's silver ammo") ──
    // A RANGED follower's silver slot is ammo, not a melee weapon (Silver.cpp header). Rounds the
    // restock (loot take / buy) stocks for a follower owning none of his kind: one fight's volley.
    inline constexpr std::int32_t kSilverAmmoStock = 20;
    // A playable TESAmmo carrying a keyword the SilverPerk's weapon tab tests (fallback
    // WeapMaterialSilver). Ammo has no enchantment. Pure form read, any thread.
    bool IsSilverAmmo(const RE::TESAmmo* a_ammo);
    // His best owned silver ammo of one kind (arrows / bolts; a bow takes arrows only, a crossbow bolts
    // only): damage, value breaking a tie. a_outCount = the stack's count. Inventory walk: worker / main pump.
    RE::TESAmmo* BestSilverAmmo(RE::Actor* a_follower, bool a_wantBolt, std::int32_t* a_outCount = nullptr);
    // RESTOCK: an ENABLED act.equip_silver rule, he actually fires a bow / crossbow (a_outBolt = his
    // kind) and owns no silver ammo of that kind. Loot / buy path (callers add the economy gates).
    bool WantsSilverAmmo(RE::Actor* a_follower, const FollowerState& a_state, bool& a_outBolt);
    // Loot: take up to kSilverAmmoStock of the best silver ammo of a_wantBolt's kind from a_src
    // (a_peek: would it take anything, no move).
    bool TakeSilverAmmoFrom(RE::Actor* a_follower, RE::TESObjectREFR* a_src, bool a_wantBolt, bool a_peek);

    // ── COMBAT WEAPON SEAM for cast/Equip.cpp (MFO-B19) ───────────────────────────────────
    // cast/Equip.cpp used to include Logistics_internal.h for THE weapon-style decision. These thin
    // wrappers (defined in EquipAuthority.cpp, over the internal inline WeaponRoles / WeaponScore /
    // RangedPickScore / AmmoOwned, which stay where they are) are the whole surface it needs, so the
    // internal header is no longer included from another subsystem. Worker domain, like
    // ComputeWeaponRoles (reads the follower's inventory + g_followers contents, #4).

    // The perk-style fields of WeaponRoles the combat pick consumes: preferKinds (Progression::WeaponKind
    // bits, 0 = no preference) and offHand (0 none/tie, 1 shield, 2 dual wield). Default = no votes.
    struct CombatWeaponStyle {
        std::uint16_t preferKinds = 0;
        std::uint8_t  offHand     = 0;
        // 1dfcuabd2pk: WeaponRoles::perkKind, carried so the combat pick scores a weapon exactly as loot / keep / buy do (1.0 = no perk weighed).
        std::array<float, 9> perkKind{ 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };
    };
    // Which Progression::WeaponKind bit a weapon IS (0 = none: a staff, fists): wraps the internal WeaponKindOf, THE classifier WeaponScore
    // uses, so the perk-effect reader (iaus/PerkEffects.cpp) asks the engine about the same kinds the weapon pick scores. Form data: any thread.
    std::uint16_t WeaponKindBits(const RE::TESObjectWEAP* a_weapon);
    // Rounds carried per ammo family (mirror of the internal AmmoOwned; For() picks the family by the
    // weapon's own record, the same test the internal one runs).
    struct CombatAmmo {
        int arrows = 0, bolts = 0;
        int For(const RE::TESObjectWEAP* a_w) const;   // defined in EquipAuthority.cpp over RangedUsesBolts (cannot drift)
    };
    CombatWeaponStyle CombatStyleFor(RE::Actor* a_follower, const FollowerState& a_state);   // wraps ComputeWeaponRoles
    CombatAmmo        CombatAmmoOwned(RE::Actor* a_follower);                                // wraps CountAmmoOwned
    // The in-role melee score every judge compares (damage x the perk-style bias): wraps WeaponScore.
    float CombatWeaponScore(const CombatWeaponStyle& a_style, const RE::TESObjectWEAP* a_weapon);
    // The ranged pick score (WeaponScore plus the has-ammo tier): wraps RangedPickScore.
    float CombatRangedScore(const CombatWeaponStyle& a_style, const RE::TESObjectWEAP* a_weapon, const CombatAmmo& a_ammo);
    // KEEP BUT NEVER WIELD (marth 2026-10-19, MFO-B308): a catalog-excluded weapon (an artifact / unique) that is
    // not a creature weapon and whose inventory entry is not quest-bound (`a_entry` may be null: no quest test).
    // Never a weapon choice of MFO (the combat judge, the owned-upgrade scan), and the per-item deny list
    // RefreshEquipDeclaration sends to Harbinger (ABI >= 33). Whatever bLootSpecialItems says. Worker road.
    bool NeverWieldWeapon(const RE::TESObjectWEAP* a_weapon, const InvSnap::Entry* a_entry);

    // OFF-CLASS WEAPON RULE (batch L, card G16, ClickUp 1dfcuabcn02). With the class tree ACTIVE, a follower whose class restricts its
    // weapons (Classes::Weapon bits; T1 and Dragonborn are unrestricted) never wields a weapon outside that set while he carries ANY
    // weapon inside it. NeverWieldWeaponFor = NeverWieldWeapon OR that rule: the per-follower form every weapon PICK loop and the
    // per-item deny list (ABI >= 33) use, so the declaration never names an off-class weapon and Harbinger refuses the engine's own
    // equip of one. When he carries NO in-set weapon the rule stands down (he would otherwise be unarmed): the fallback is allowed,
    // OffClassTick then tells the player once and switches the damage penalty on (faction MFOC_OffClassWeapon rank 1, the add-on's
    // ModAttackDamage x0.5 perk). Bound weapons are never off-class. Worker road.
    bool NeverWieldWeaponFor(RE::Actor* a_follower, const RE::TESObjectWEAP* a_weapon, const InvSnap::Entry* a_entry);
    void OffClassTick(RE::Actor* a_follower);

    // The APMF equip authority is SUPPORTED (APMF present, ABI >= 9, bApmfEquipAuthority):
    // the direct equip sites stay out, claimed or refused (no decline-fallback, 2026-09-28).
    bool EquipAuthorityLive(RE::FormID a_follower);
    // Rebuild the declared worn set and SEND it iff it changed (never a forced
    // re-issue, F3). a_holdRight/a_holdLeft: Actuation's ForcedHold ledger (ABI
    // v9: 0 = no hold, the hand is NOT owned and carries no entry -- never "read
    // the hand"; every road passes the ledger, Actuation::ForcedHoldFor OOC);
    // a_leftReserved: a cast holds/claims the left, so nothing left (not owned,
    // not declared); a_judgeArmor: include the owned-armor upgrade pick
    // (the OOC service road) -- the combat road passes false and declares worn
    // armor as is (F9). Worker only (#4). Claims on first use (re-validating a
    // kept handle, F2); releases when the gate is off.
    void RefreshEquipDeclaration(RE::Actor* a_follower, const FollowerState& a_state,
                                 RE::FormID a_holdRight, RE::FormID a_holdLeft,
                                 bool a_leftReserved, bool a_judgeArmor, const char* a_why);
    // feat/mfo-torch-ch17: true when a STANDING torch declaration (Light|Left owned) is still on a follower who is
    // now in combat or whose declaration builds stopped; cast/Equip.cpp ReconcileForcedWeapon (every in-combat
    // lap) then re-sends the declaration so it ends. Worker. Defined in logistics/Upkeep.cpp.
    bool TorchDeclarationDue(RE::Actor* a_follower);
    // The bound WEAP forms whose BoundItemEffect is live on a_follower right now
    // (sorted, deduped; worker, read-only). The declaration carries them while
    // live; Actuation's in-combat lap compares this to trigger a re-declaration.
    std::vector<RE::FormID> LiveBoundWeapons(RE::Actor* a_follower);
    // cast/Equip.cpp just asked this bound weapon OFF (which ends its effect): LiveBoundWeapons leaves it out until the effect is
    // over, so it is not declared back into his hand meanwhile. Worker.
    void NoteBoundLetGo(RE::FormID a_follower, RE::FormID a_weapon);
    void ResendEquipDeclaration(RE::FormID a_follower);   // drop ONLY the change detector so the next rebuild is sent (MFO-B41); player picks kept

    // ── THE LOADED-WORLD REFERENCE WALK (logistics/LootScan.cpp; ENGINE_NOTES §0.30, corrected 2026-10-20) ──
    // MFO's replacement for RE::TES::ForEachReference / ForEachReferenceInRange, which MFO must NOT call: the fork's
    // TES.h guards the AE +8 shift before TES::worldSpace with SKYRIM_SUPPORT_AE, a macro nothing defines, so CommonLib
    // reads worldSpace at +0x140 while 1.6.1170 and 1.7.104 keep it at +0x148. Both CommonLib walks end with
    // `worldSpace->GetSkyCell()`, so in an exterior on AE they hand the engine whatever sits at +0x140 (two floats)
    // as a TESWorldSpace* and fault (crash4 2026-07-22, the temple door crash 2026-10-20).
    // Same walk, same order: the player's interior cell, or every ATTACHED grid cell, then the worldspace's sky cell.
    // The worldspace is read at the offset verified per exact build (Runtime.h); the sky cell is the plain member the
    // engine's GetSkyCell reads (+0xF8, never the call: GetSkyCell CREATES a missing sky cell). An unverified runtime
    // skips the sky cell. The InRange form keeps CommonLib's 4096-unit grid-cell prefilter and the cell-level radius
    // test. MAIN THREAD ONLY (the grid and the cell lists change while cells stream; LootScan.cpp crash4).
    void ForEachLoadedRef(const std::function<RE::BSContainer::ForEachResult(RE::TESObjectREFR*)>& a_fn);
    void ForEachLoadedRefInRange(const RE::NiPoint3& a_origin, float a_radius,
                                 const std::function<RE::BSContainer::ForEachResult(RE::TESObjectREFR*)>& a_fn);

#ifdef MFO_DEV_SELFTEST
    // IAUS TOWN DEV SEAMS (town redo T1, logistics/TownPlan.cpp; Docs/SELFTEST.md town.*). WORKER only (SelfTest::Tick).
    namespace Town {
        // DevNeeds: the REAL town needs reader on his real inventory with Sentient AI set to a_sentientAi on a COPY of his state and his health
        // stock optionally read as 0 (his inventory and his rows untouched).
        struct DevNeedsOut {
            bool        iausOn = false;      // Town::IausOn on the copy
            bool        history = false;     // his ledger has measured a stock change this window (false = cold start: the floor alone)
            int         healthFloor = 0, healthTarget = 0, healthHave = -1, healthQuota = 0;
            int         healthUsed = 0, healthAccrued = 0;   // the ledger's window for health
            std::string line;                // the [town] wants text
        };
        void DevNeeds(RE::Actor* a_follower, const FollowerState& a_state, bool a_healthAsZero, bool a_sentientAi, DevNeedsOut& a_out);

        // DevPlanTown (plan 5.2's seam): the real needs reader (as DevNeeds) and the REAL Errand::Trip::Plan over SYNTHETIC shops, under a chosen
        // switch value and table for this one call (both put back before it returns). Nothing is dispatched, saved or walked.
        struct DevShop {
            RE::FormID    key = 0;            // any unique id (the plan key; no form behind it)
            std::string   name;
            float         dist = 0.0f;        // straight-line distance from him (no position: the planner's fallback)
            std::uint32_t stock = 0;          // bit n = it carries AND stocks TradeBridge::NeedCat kind n
            std::vector<std::pair<RE::FormID, std::int32_t>> sell;   // rows only this shop accepts: a Skyrim.esm form, its gold (count 1)
            std::int32_t  chestGold = -1;     // -1 = unknown (uncapped)
        };
        struct DevPlanIn {
            bool  healthAsZero = true;
            bool  sentientAi = false;         // iausCombat on the copy of his state
            int   iausTown = -1;              // -1 = the INI switches, 0 = forced off, 1 = forced on (Town::IausGlobal for the call)
            bool  shippedTable = true;        // the run's table starts from the shipped one (false = the live town.txt one)
            std::vector<std::pair<std::string, float>> knobs;   // town.txt rows applied on top (name without "town.")
            int   purse = 0;
            float carry = 0.0f;
            int   minSell = 0, minPurse = 0;  // Trip::Inputs (the INI values a real plan passes)
        };
        struct DevPlanOut {
            bool          ran = false;        // Trip::Plan was called
            std::string   error;              // the fixture was refused (nothing ran)
            bool          planned = false;    // Trip::Plan's return
            std::string   line, wants;        // the TRIP plan line's body, the [town] wants text
            std::uint32_t needKinds = 0;      // the needs handed to the planner
            struct StopOut { std::string name; std::uint32_t needKinds = 0; int sellRows = 0; std::int64_t sellValue = 0; };
            std::vector<StopOut> stops;       // in visit order
        };
        void DevPlanTown(RE::Actor* a_follower, const FollowerState& a_state, const std::vector<DevShop>& a_shops, const DevPlanIn& a_in, DevPlanOut& a_out);
    }
#endif
}
