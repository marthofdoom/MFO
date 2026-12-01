// logistics/LootScan.cpp -- the loot SCAN: LootNearby (candidate search, claims,
// travel legs, move-on), StripCorpse and the excursion scan.
// Split out of the old native/Logistics*.cpp by the wave-2 subsystem-folder split
// (2026-09-25): a pure move, proven function by function with tools/splitcheck.
#include "Logistics_internal.h"
#include "GemRules.h"
#include "apmf/APMFBridge.h"   // ROAD 2 (A/B): ch.19 kIntent_Travel loot travel
#include "TeleportCompat.h"    // follower-teleport mod leash clamp (86e3ec824)
#include "Errand.h"            // TOWN PHASE 2 R8: Errand::Smith (the smithing want list: loose materials, the always-on pass)
#include "LocationTypes.h"     // TOWN RUN 5 (R2): TownAnchor, the errand town that bars container excursions
#include "Runtime.h"           // ForEachLoadedRef: the per-build TES::worldSpace offset
#include <mutex>               // ForEachLoadedRef: the one-time unknown-build warning

namespace MFO::Logistics {

        // ROAD 2's ARRIVAL RADIUS (bLootTravelViaApmfTravel), game units. NOT a new
        // number: it is EXACTLY what the ch.9 control road writes into
        // MFO_APMFLootTravelPackage<slot>'s stop radius (Packages.cpp kAPMFTravelRadius),
        // so he parks in the same place on both roads and the A/B compares the delivery
        // mechanism only. It is INSIDE ch.19's [50,512] clamp (a clamp would break that
        // parity silently) and BELOW MFO's kArrivalDist
        // of 200, which a corpse's grown grab radius only widens -- so MFO declares
        // ARRIVED and transfers while he is still closing. Above 200 he would park
        // beyond MFO's reach, ch.19 would end the leg there, and no pickup would run.
        constexpr float kCh19LootArrivalRadius = 128.0f;
        // LP-M2 door leg: the POINT sits 96 u in front of the door, so with this radius he
        // parks 96..160 u from the door ref -- inside MFO's kArrivalDist (200 u) for the pick,
        // outside the door's own portal. 64 is inside ch.19's [50, 512] clamp.
        constexpr float kCh19PointArrivalRadius = 64.0f;

        // RETARGET an in-flight excursion's leg to a_ref (moved out of LootNearby's excursion
        // branch unchanged, LP-M2, so the lockpick door leg reuses it). ROAD CHOICE, LEG
        // BOUNDARY (A/B): a leg in flight FINISHES ON THE ROAD IT STARTED -- the decision is
        // the live ch.19 leg itself (APMF-side truth, one record per slot), never the switch,
        // so a mid-excursion flip cannot split a slot. Road 2 re-points in place.
        bool RetargetExcursionLeg(RE::Actor* a_follower, int a_slot, RE::TESObjectREFR* a_ref,
                                  Category a_cat, RE::ActorValue a_want, float a_df,
                                  Clock::time_point a_now, const RE::NiPoint3* a_point) {
            if (!a_follower || !a_ref || a_slot < 0 || a_slot >= Packages::kMaxLootSlots) return false;
            TravelIntent& tr = g_travelSlots[a_slot];
            const RE::FormID rid = a_ref->GetFormID();
            const bool ch19Leg = APMFBridge::HasLootTravelLeg(a_slot);
            // A POINT leg (LP-M2 door leg) exists only on road 2: MFO's own travel package takes
            // a REFERENCE, and the only MFO XMarker is the session evict marker (#73, the inert
            // alias occupant) -- moving it to a door would couple two lifecycles, and minting
            // markers is exactly what ch.19's kTravel_ToPosition already does and cleans up.
            if (a_point && !ch19Leg) return false;
            const bool legTook = a_point
                ? APMFBridge::ClaimLootTravelToPoint(a_follower->GetFormID(), *a_point, a_slot, kCh19PointArrivalRadius)
                : ch19Leg
                ? APMFBridge::ClaimLootTravel(a_follower->GetFormID(), rid, a_slot,
                                              kCh19LootArrivalRadius)
                : Packages::LootTravelRetarget(a_follower, a_ref, a_slot);
            if (!ch19Leg && legTook)
                spdlog::info("[loot-road] {:08X}: RETARGET road=MFOPKG dest={:08X} slot={} "
                             "radius={:.0f} handle=-",
                             a_follower->GetFormID(), rid, a_slot, 128.0f);
            if (!legTook) return false;
            // 11-17g: ask the guard question at the retarget (PEEK: posts the scan, stamps nothing) so the answer is cached before he arrives.
            (void)TheftGate::GuardCheck(a_follower, a_ref, LooseRef(a_ref) ? TheftGate::Road::Loose : TheftGate::Road::Corpse, false, /*a_peek*/ true);
            tr.target   = a_ref->GetHandle();
            tr.cat      = a_cat;
            tr.want     = a_want;
            tr.deadline = TravelDeadline(a_df, a_now);
            tr.phase    = TravelPhase::Walking;
            tr.lastPos    = a_follower->GetPosition();   // reset no-progress tracker
            tr.progressAt = a_now;
            tr.stolenSince = {};      // fresh leg -> fresh theft episode
            // Fresh leg -> fresh ENGAGEMENT observation (DIAG-2026-09-06):
            // a retarget rewrites the package's runtime target, so the
            // previous leg's "engaged" reading says nothing about this one.
            tr.legEngaged        = false;
            tr.legStart          = a_now;
            tr.nextLegPkgDiag    = {};   // -> first Walking tick reports
            tr.emptySince        = {};   // a fresh leg: the batch is not empty, and no guard hold is running
            tr.guardHoldSince    = {};
            return true;
        }

        bool LootNearby(RE::Actor* a_follower, Category a_cat, Clock::time_point a_now,
                        RE::ActorValue a_potionWant,
                        LootMode a_mode) {
            // §22g ABSOLUTE BAR, ahead of every delay and waiver: never mutate a
            // container while the player has ANY container menu open -- it breaks
            // the vanilla menu building its list from that container (MEO m19e).
            if (auto* ui = RE::UI::GetSingleton();
                ui && ui->IsMenuOpen(RE::ContainerMenu::MENU_NAME)) {
                return false;
            }
            // STUCK AT HIS OWN ORIGIN (field 2026-10-19): a cooldown after N different targets all blocked at
            // one spot -- no new excursion from that box (StuckAtOrigin.cpp). Quiet: the trigger logged loudly.
            if (StuckAtOriginCooldown(a_follower, a_now)) return false;
            // INTERIM GUARD GATE (marth 2026-11-11, ClickUp 1dfcuabczbg): no looting while a guard can see him. TheftGate.cpp.
            // Inside a town the bar is follower-level for every category. Outside one it moves into the candidate filter (below), so an
            // unowned corpse (marth 2026-11-13: guard check skipped outside towns) is not barred by it; Pending still bars (fail closed).
            const auto guardAns = TheftGate::GuardCheck(a_follower, nullptr, TheftGate::Road::Guard, false);   // == GuardInterim(...) != Clear
            const bool guardSeen = guardAns != TheftGate::GuardState::Clear;
            const bool guardPending = guardAns == TheftGate::GuardState::Pending;   // no answer yet: NOT a verdict (field 11-17c F1)
            // A town stays barred at the follower level unless a hostile-to-the-player body is known (L1, 2026-11-17: its guard check is waived,
            // so the per-candidate filter below decides); with none known the early exit is the old one.
            if (guardSeen && TheftGate::PlayerInTown() && !TheftGate::HostileDeathsKnown()) {
                if (guardPending && a_mode == LootMode::kExcursion) g_scanGuardPending = true;   // hold the batch, never read as "nothing left"
                return false;
            }
            // PLAYER-COMBAT INTERRUPT (marth: "player entering combat must
            // immediately cancel a loot excursion and pull followers back").
            // A follower must never BEGIN or CONTINUE a loot action while the
            // player is fighting -- looting is an out-of-combat errand and it
            // does not get to keep running the tick the player needs him
            // back for. Deliberately the PLAYER's IsInCombat(), never this
            // follower's own: a follower can sit a full room away from the
            // fight for several ticks before his OWN combat state flips,
            // which is exactly the "wanders off looting mid-fight" gap this
            // closes. The engine-side claim/alias itself is released by the
            // fast global backstop in ServiceFollower (Logistics.cpp,
            // ~133 ms-scale -- runs on every out-of-combat service call for
            // ANY follower, not gated on this follower's own 1 s logistics
            // cadence); returning false HERE, at every loot call site (the
            // per-tick dispatch loop and RunExcursionScan both route through
            // this one function), stops the loot judge from re-arming or
            // continuing a leg in the meantime -- so the cancel and the loot
            // system's own re-evaluation never fight each other on the next
            // tick. No blacklist, no state left behind: when combat ends the
            // very next service tick re-evaluates from a clean slate and can
            // resume the SAME corpse immediately.
            if (LootPartyInCombat())   // the player OR any party member (marth 2026-11-17); the service backstop ends the live trip, once
                return false;
            // BEHAVIOUR LAYER: hold looting while the player is ACTIVELY stealthing,
            // not merely crouched. A stealth build spends most of the dungeon in
            // sneak; a blanket block there means logistics looting effectively never
            // happens (Fable). Hold only when sneaking coincides with a drawn weapon
            // or combat -- the moments a follower breaking off would actually blow it.
            if (PlayerActivelyStealthing()) {
                static Clock::time_point s_nextSneakLog{};
                if (a_now >= s_nextSneakLog) {
                    s_nextSneakLog = a_now + std::chrono::seconds(10);
                    spdlog::info("[loot] {:08X} holding -- player stealthing (sneak + armed/combat)",
                                 a_follower->GetFormID());
                }
                return false;
            }
            // PLAYER HOME: don't loot your own house unless opted in (default OFF).
            if (!Config::g_lootInPlayerHomes.load() && InPlayerHome())
                return false;
            // WALK ACTOR-ANCHORED CELLS, NOT TES::ForEachReferenceInRange.
            // crash4 (2026-07-22, exterior Wilderness): TES::ForEachReferenceInRange
            // ends its exterior branch with `worldSpace->GetSkyCell()`, and
            // TES::worldSpace was a TORN pointer (0x450FE000_45242000 -- two
            // mismatched 32-bit halves) because the engine was mid worldspace/cell
            // stream. It chases three engine-owned pointers (gridCells, worldSpace,
            // skycell) that churn during a transition. A ref's parent cell, when
            // ATTACHED, iterates only its own reference list (no worldspace deref
            // at all -- see TESObjectCELL::ForEachReferenceInRange). The IsAttached
            // gate also skips the walk outright during a transition, which is
            // exactly when those pointers are unstable.
            //
            // RC#4 (marth: "skipped a second gold pile on the SAME table"): a
            // single-cell walk goes BLIND across exterior cell borders -- the deck
            // scan's ref count swung 1394 -> 132 -> 84 as the follower crossed
            // boundaries, and the table's other pile/potions sat unseen in the
            // neighbour cell. So scan up to three ACTOR-ANCHORED attached cells --
            // the follower's, the player's, and the live travel TARGET's -- each
            // reached through a ref we already hold (same safety class as before;
            // still zero TES/worldspace derefs). The target's cell is the one that
            // makes an excursion loot a table OUT: once he walks at pile 1, pile 2
            // beside it becomes visible even from another cell.
            auto* cell = a_follower->GetParentCell();
            if (!cell || !cell->IsAttached()) return false;
            const auto origin = a_follower->GetPosition();
            const float kLootRadius = Config::g_lootRadius.load();   // tunable, one snapshot per walk

            // THE CONFIDENCE LEASH (core tenet, DESIGN behaviour layer). A
            // candidate must be within this follower's confidence-scaled distance
            // FROM THE PLAYER -- bold when safe (leash -> max, ranges out),
            // cautious when hurt/fighting (leash -> min, stays close). Measured to
            // the PLAYER, while the scan radius above is measured to the FOLLOWER.
            // TELEPORT-MOD CLAMP (86e3ec824): while a detected follower-teleport
            // mod's condition holds (AFT: the player's weapon drawn) the leash is
            // capped under its teleport distance, so no trip is ever planned past
            // where that mod yanks him back. Unclamped it IS LeashRadius.
            const TeleportCompat::LeashView leashView = TeleportCompat::View(a_follower);
            const float leash = leashView.leash;
            auto* pc = RE::PlayerCharacter::GetSingleton();
            const RE::NiPoint3 playerPos = pc ? pc->GetPosition() : origin;

            // HOW FAR HE WILL WALK to a body (follower-relative). marth's tenet:
            // the confidence LEASH is his range, not a fixed room. So the walk
            // limit IS the leash -- bold when safe (ranges across rooms), cautious
            // when hurt. fTravelRadius is only a hard ceiling now (default raised
            // high), for anyone who wants to clamp it below the leash. Previously
            // the fixed 768 hid most in-leash bodies (deck: 6 eligible, only the 2
            // inside 768 ever attempted).
            const float walkLimit = std::min(leash, Config::g_travelRadius.load());

            // Eligible loot sources, collected inside the walk and acted on after
            // it. Bounded so a room full of corpses cannot make the tick unbounded
            // -- but the cap is applied in ARBITRARY cell-list order, BEFORE the
            // closest-first sort, so keep it generous: a low cap could drop a NEAR
            // source in favour of far ones iterated earlier ("ignores near, walks
            // far", audit). The HasLoot gate already trims to the few bodies that
            // hold the wanted category, so hitting even this is uncommon.
            constexpr size_t kMaxCandidates = 48;
            std::vector<RE::ObjectRefHandle> candidates;
            candidates.reserve(kMaxCandidates);

            // DIAGNOSTIC counters (marth: "nothing looted" -- find WHICH stage
            // drops the corpse). Logged rate-limited below.
            int dRefs = 0, dLootable = 0, dOwned = 0, dOffLimits = 0, dLocked = 0, dNotYet = 0, dLeash = 0, dEmpty = 0, dGuard = 0;

            // TOWN RUN 5 (marth R2): in an errand town (the player's location sits under a TownAnchor while town errands run) container-loot excursions are
            // suppressed, EXCEPT LOTD museum loot (Category::Museum): a town's chests and barrels are other people's stock and the errand owns his time there.
            // Corpses and loose items are unchanged. One INFO line per follower-scan that suppressed something, at most every 30 s.
            const RE::BGSLocation* townBars = nullptr;
            if (a_cat != Category::Museum && Config::g_townErrands.load() && APMFBridge::ErrandSupported() && pc)
                townBars = LocationTypes::TownAnchor(pc->GetCurrentLocation());
            int dTownBarred = 0;

            // The scanned cell set (see the crash4/RC#4 note above): follower's
            // cell always; player's and live travel-target's when attached and
            // distinct. All anchored to refs in hand -- never TES globals.
            RE::TESObjectCELL* cells[3] = { cell, nullptr, nullptr };
            int nCells = 1;
            auto addCell = [&](RE::TESObjectREFR* a_anchor) {
                if (!a_anchor) return;
                auto* c = a_anchor->GetParentCell();
                if (!c || !c->IsAttached()) return;
                for (int i = 0; i < nCells; ++i)
                    if (cells[i] == c) return;   // dedupe (interiors: all one cell)
                if (nCells < 3) cells[nCells++] = c;
            };
            addCell(pc);
            if (auto* sl = SlotOf(a_follower->GetFormID())) {
                auto tp = sl->target.get();
                addCell(tp.get());
            }

            // Lazily built ONCE per LootNearby(Category::Equipment) call (the
            // Equipment loose-item test needs it; every other category
            // ignores it). Built from the follower's own gear, so it does not
            // change ref-to-ref within this one scan -- see BuildEquipmentContext.
            bool             equipCtxBuilt = false;
            EquipmentContext equipCtx;
            // The ammo keep target for the Arrows / Bolts loose branch (86e3f9pkg), built
            // lazily once per scan exactly as LootAmmo computes it (-1 = not yet).
            // Per kind (0 arrows, 1 bolts): the IAUS steal scan may test both kinds in one scan (STEAL FOLLOWS LOOT).
            int              ammoTarget[2] = { -1, -1 };
            std::vector<AmmoStack> ammoHeld[2];   // HeldAmmo, read with ammoTarget (once per scan and kind)
            // STEAL FOLLOWS LOOT (marth 11-30, iaus/LootNeed.h StealLootKinds): the loot categories the IAUS steal scan follows, once per scan.
            const std::vector<Category> stealCats = (a_cat == Category::Steal && g_iausStealScan && g_svc)
                ? IausStealLootCats(a_follower, *g_svc) : std::vector<Category>{};
            // WHO MAY STEAL WHICH KIND (marth 11-30): the act.steal row's superset asks MayStealKind per kind with this tier, read once per scan.
            const int stealTier = a_cat == Category::Steal ? StealClassTier(a_follower->GetFormID()) : Iaus::kStealNoClassGate;

            auto scanOne =
                [&](RE::TESObjectREFR* a_ref) {
                    if (candidates.size() >= kMaxCandidates) return RE::BSContainer::ForEachResult::kStop;
                    ++dRefs;
                    RE::TESObjectREFR* ref = a_ref;
                    if (ref == a_follower) return RE::BSContainer::ForEachResult::kContinue;
                    if (ref->IsDisabled() || ref->IsMarkedForDeletion())
                        return RE::BSContainer::ForEachResult::kContinue;

                    // A lootable ref is a CORPSE (dead actor) or a CONTAINER --
                    // things we TRANSFER an inventory out of. Living actors are
                    // never touched (that is pickpocketing).
                    //
                    // LOOSE world items are excluded from the plain lootable
                    // test above for the ACQUIRE MECHANISM's sake, never by
                    // item type. Picking a loose ref up natively is
                    // PickUpObject, which tears down the ref's 3D and mutates
                    // the cell -- and this whole tick runs on a BSJobs JOB
                    // WORKER (§0.30), overlapping the streaming threads, the
                    // crash4 class. Re-queuing via SKSE AddTask does NOT
                    // escape it: the task queue itself is drained inside
                    // Job_Post_process on a worker (§0.30, INVARIANTS #72), so
                    // there is no main-thread hop to be had from here. Route
                    // 2b sidesteps the mechanism problem entirely -- the
                    // ENGINE does the pickup via ObjectReference.ActivateRef,
                    // marshalled to the MAIN thread (Logistics.cpp's excursion
                    // arrival), which works identically for ANY object type.
                    // So the whitelist below is a PER-CATEGORY ELIGIBILITY
                    // test, generalized (marth: "act.loot_soul_gems should
                    // pick up a loose soul gem" etc, same rule as a
                    // container, one decision path, two sources): every
                    // branch calls the EXACT predicate the matching
                    // HasLoot/Loot* container function already runs on a
                    // single item, so a loose item and a contained one are
                    // judged identically. NEVER-LOOT quest/catalog gating
                    // (LooseSpecialItemBlocked, just above LootNearby) applies
                    // wherever the container version applies it; categories
                    // whose container form has no such gate (Arrows/Bolts/
                    // Potions/Lockpicks/Gold) get none here either.
                    bool lootable = false;
                    bool loose    = false;   // route 2b: a loose WORLD item, not an inventory
                    if (auto* actor = ref->As<RE::Actor>()) {
                        lootable = actor->IsDead();
                    } else if (auto* base = ref->GetBaseObject()) {
                        lootable = base->Is(RE::FormType::Container);
                        if (lootable && townBars) { lootable = false; ++dTownBarred; }   // run 5 R2: no container excursions in an errand town
                        // ACQUIRE PROBE (route 2b) WHITELIST: a loose world
                        // ref that HasLoot's matching category would have
                        // taken out of a container is a candidate too. It
                        // rides the SAME excursion machinery (walk to it;
                        // every gate below still applies) and the acquire
                        // happens at ARRIVAL via a native ActivateRef in the
                        // excursion driver -- NEVER an in-place PickUpObject
                        // (the worker trap the comment above describes).
                        if (!lootable) {
                            constexpr RE::FormID kGold001Ref  = 0x0000000F;   // see LootGold
                            constexpr RE::FormID kLockpickRef = 0x0000000A;   // see LootLockpicks
                            // One category's loose test (sets lootable / loose). A lambda so the IAUS steal scan (below the switch) can run the
                            // SAME test of every loot category it follows (STEAL FOLLOWS LOOT); every other scan runs it once for a_cat.
                            const auto looseFor = [&](Category a_c) {
                            switch (a_c) {
                            case Category::Arrows:
                            case Category::Bolts:
                                // + THE SWAP-UP RULE (86e3f9pkg): a loose stack is
                                // taken iff LootAmmo's restock take would take it out
                                // of a body (LooseAmmoQualifies, SwapUp.cpp); the
                                // keep target is computed once per scan, as LootAmmo does.
                                if (auto* ammo = base->As<RE::TESAmmo>();
                                    ammo && AmmoIsBolt(ammo) == (a_c == Category::Bolts)) {
                                    const bool wantBolt = a_c == Category::Bolts;
                                    const int  ak = wantBolt ? 1 : 0;
                                    if (ammoTarget[ak] < 0) {
                                        const bool uses = g_svc && UsesAmmoKind(
                                            g_svc, ComputeWeaponRoles(a_follower, *g_svc), wantBolt);
                                        ammoTarget[ak] = AmmoKeepTarget(g_svc, wantBolt, uses);
                                        ammoHeld[ak]   = HeldAmmo(a_follower, wantBolt);   // once per scan
                                    }
                                    if (LooseAmmoQualifies(a_follower, ref, ammo, wantBolt, ammoTarget[ak], ammoHeld[ak]))
                                        lootable = loose = true;
                                }
                                break;
                            case Category::Gold:
                                // Gold001 OR a coin item (OCF / COIN's list) --
                                // same test LootGold runs per inventory item --
                                // OR an un-harvested COIN coin PURSE (a FLORA ref,
                                // harvested by the arrival ActivateRef; 86e3f9pkg).
                                if (base->GetFormID() == kGold001Ref || IsCoinLoot(base) ||
                                    IsCoinPurseFlora(ref, base))
                                    lootable = loose = true;
                                break;
                            case Category::Valuables:
                                // Gold folds into Valuables (marth 2026-09-05)
                                // plus any value-dense loose MISC (the
                                // LootValuables/IsValuableMisc rule) -- a
                                // loose ref qualifies iff a container holding
                                // it would have been looted. The MISC branch
                                // is quest/catalog-gated like its container
                                // form (LootValuables); gold is not, matching
                                // LootGold.
                                if (base->GetFormID() == kGold001Ref || IsCoinLoot(base) ||
                                    IsCoinPurseFlora(ref, base)) {
                                    lootable = loose = true;
                                } else if (IsValuableMisc(base) &&
                                           !LooseSpecialItemBlocked(ref, base->GetFormID())) {
                                    lootable = loose = true;
                                }
                                break;
                            case Category::Potions:
                                // Loose potion on a surface (marth field: Stenvar
                                // walked past a health potion on a table). The
                                // ownership gate below (ref->GetOwner) still
                                // skips inn/shop/home stock. Match LootPotions'
                                // item test (want + low-power floor) so a loose
                                // potion qualifies iff the loot would take it.
                                if (auto* alc = base->As<RE::AlchemyItem>()) {
                                    if (g_svc && IausLootOn(*g_svc)) {   // IAUS looting: the same per-item scorer as the container road (F7)
                                        if (IausLooseConsumableWanted(a_follower, alc)) lootable = loose = true;
                                        break;
                                    }
                                    const bool wantOk =
                                        a_potionWant == RE::ActorValue::kNone
                                            ? IsDrinkablePotion(alc)
                                            : (PotionRestores(alc) == a_potionWant);
                                    const float fl  = PotionLootFloor();
                                    const float mag = PotionMagnitude(alc);
                                    if (wantOk && !(fl > 0.0f && mag > 0.0f && mag < fl))
                                        lootable = loose = true;
                                }
                                break;
                            case Category::Lockpicks:
                                // FormID match, same as LootLockpicks -- Free
                                // tier, weightless, nobody competes for it.
                                if (base->GetFormID() == kLockpickRef)
                                    lootable = loose = true;
                                break;
                            case Category::Jewelry:
                                // Same predicate LootJewelry runs per item
                                // (IsJewelryPiece), plus its quest/catalog gate.
                                if (auto* armo = base->As<RE::TESObjectARMO>();
                                    armo && IsJewelryPiece(armo) &&
                                    !LooseSpecialItemBlocked(ref, armo->GetFormID()))
                                    lootable = loose = true;
                                break;
                            case Category::SoulGems:
                                // Same predicate LootSoulGems runs per item
                                // (IsSoulGemItem), plus its quest/catalog gate.
                                if (IsSoulGemItem(base) &&
                                    !LooseSpecialItemBlocked(ref, base->GetFormID()))
                                    lootable = loose = true;
                                break;
                            case Category::Ingredients:
                                // Same predicate LootIngredients runs per item
                                // (IsIngredientItem), plus its quest/catalog gate.
                                if (IsIngredientItem(base) &&
                                    !LooseSpecialItemBlocked(ref, base->GetFormID()))
                                    lootable = loose = true;
                                break;
                            case Category::Equipment:
                                // GENERALIZED (marth): a bare weapon/armor
                                // lying on the ground is judged by the EXACT
                                // rule LootEquipment applies inside a
                                // container scan -- LooseEquipmentQualifies
                                // shares LootEquipment's context builder and
                                // per-item predicate (both just above
                                // LootHere), so the two never drift apart.
                                // IsCreatureWeapon/IsCreatureArmor (checked
                                // inside LooseEquipmentQualifies) preserve the
                                // exact protection that stopped a follower
                                // looting a creature's own weapon.
                                if ((base->As<RE::TESObjectWEAP>() || base->As<RE::TESObjectARMO>()) &&
                                    !LooseSpecialItemBlocked(ref, base->GetFormID())) {
                                    if (!equipCtxBuilt) {
                                        equipCtx      = BuildEquipmentContext(a_follower);
                                        equipCtxBuilt = true;
                                    }
                                    if (LooseEquipmentQualifies(a_follower, base, equipCtx))
                                        lootable = loose = true;
                                    // MEO-aware (GemRules): unidentified loose gear stays ignored, but MEO's own
                                    // title marks a SOCKETED one -- it is fetched for its gems (same source bar below).
                                    else if (GemRules::LooseNamedGemmed(ref, base))
                                        lootable = loose = true;
                                }
                                break;
                            case Category::SmithMats:
                                // TOWN PHASE 2 R8: a loose ingot / leather / strip lying around, iff it is on his CURRENT smithing want
                                // list (ruling Q5; nothing else is a candidate). The same list the container take (LootSmithMaterials)
                                // reads, plus its quest/catalog gate like the other special-item categories.
                                if (Errand::Smith::Wanted(a_follower->GetFormID(), base->GetFormID()) > 0 &&
                                    !LooseSpecialItemBlocked(ref, base->GetFormID()))
                                    lootable = loose = true;
                                break;
                            case Category::Steal:
                                // ACT.STEAL (card G13): the loose-item loot selection as a SUPERSET, owned items included. Every predicate is the
                                // one the matching act.loot_* category runs on a loose ref (gold / coin items / purses, valuable MISC, jewellery,
                                // soul gems, ingredients, any drinkable, lockpicks); equipment and ammo are the loot rules' business. A sneaking
                                // follower only (the pre-check needs it anyway; this saves the walk). The owner bars are replaced by
                                // Steal::LooseBarred + the witness pre-check at arrival and at the write.
                                if (!a_follower->IsSneaking()) break;
                                // (the IAUS steal scan never reaches here: it follows looting's own tests, below the switch)
                                // WHO MAY STEAL WHICH KIND (marth 11-30, iaus/LootNeed.h kStealMinTier / MayStealKind): each predicate names its loot
                                // kind and the one reader decides (coin, valuables, jewellery: T3+ thieving classes; classes off: the row's own target).
                                if (base->GetFormID() == kGold001Ref || IsCoinLoot(base) || IsCoinPurseFlora(ref, base)) {
                                    if (Iaus::MayStealKind(Iaus::LootKind::Gold, stealTier)) lootable = loose = true;
                                } else if (base->GetFormID() == kLockpickRef) {
                                    if (Iaus::MayStealKind(Iaus::LootKind::Lockpicks, stealTier)) lootable = loose = true;
                                } else if ((IsValuableMisc(base) || IsSoulGemItem(base) || IsIngredientItem(base)) &&
                                           !LooseSpecialItemBlocked(ref, base->GetFormID())) {
                                    const Iaus::LootKind k = IsSoulGemItem(base) ? Iaus::LootKind::SoulGems
                                                           : IsIngredientItem(base) ? Iaus::LootKind::Ingredients : Iaus::LootKind::Valuables;
                                    if (Iaus::MayStealKind(k, stealTier)) lootable = loose = true;
                                } else if (auto* armo = base->As<RE::TESObjectARMO>();
                                           armo && IsJewelryPiece(armo) && !LooseSpecialItemBlocked(ref, armo->GetFormID())) {
                                    if (Iaus::MayStealKind(Iaus::LootKind::Jewelry, stealTier)) lootable = loose = true;
                                } else if (auto* alc = base->As<RE::AlchemyItem>(); alc && IsDrinkablePotion(alc)) {
                                    if (Iaus::MayStealKind(Iaus::LootKind::Potions, stealTier)) lootable = loose = true;
                                }
                                break;
                            case Category::Museum:
                                // LOTD (86e3f9pkg, marth: "people would see loose LoTD
                                // items ignored"): a loose relic the museum still needs,
                                // by the same want LootMuseum takes from a container
                                // (logistics/Lotd.cpp LooseMuseumQualifies).
                                if (LooseMuseumQualifies(ref, base))
                                    lootable = loose = true;
                                break;
                            default: break;
                            }
                            };
                            if (a_cat == Category::Steal && g_iausStealScan) {
                                // STEAL FOLLOWS LOOT (marth 11-30: "stealing has the same rules as looting"): an OWNED loose item is a candidate iff a
                                // loot category the steal road follows (stealCats, best first) takes it by its OWN loose test. Sneaking only (the
                                // steal road's pre-check needs it). The witness / source bars of the Steal road below are unchanged.
                                if (a_follower->IsSneaking() && !stealCats.empty())
                                    IausNeedStealWants(a_follower, ref, base, stealCats, [&](Category a_c) {
                                        looseFor(a_c);
                                        return loose;
                                    });
                            } else {
                                looseFor(a_cat);
                            }
                        }
                    }
                    if (!lootable) return RE::BSContainer::ForEachResult::kContinue;
                    // batch L: act.steal takes LOOSE items only (a corpse or a container is the loot rules' road, and the
                    // theft gate bars every owned copy there); act.pick_locks wants a LOCKED CONTAINER only (never a corpse,
                    // never a loose ref, never an unlocked chest: nothing to pick).
                    if (a_cat == Category::Steal && !loose) return RE::BSContainer::ForEachResult::kContinue;
                    if (a_cat == Category::PickLocks &&
                        (loose || ref->As<RE::Actor>() || !ref->IsLocked()))
                        return RE::BSContainer::ForEachResult::kContinue;
                    ++dLootable;

                    // THE LOOSE-ITEM SOURCE BAR (86e3f9pkg, crime safety): the item is
                    // eligible for its category; may it be taken from where it LIES?
                    // Museum displays, player storage / homes / the museum halls, a
                    // quest item, owned / off-limits, a civilised place with an owned
                    // cell (what the player drops is fair game: marth 2026-09-27) -- LooseRefBarred (LootTake.cpp) has the list.
                    // Unconditional (no toggle opens it). Each ref's reason is logged
                    // ONCE (worker-only set, cleared at a cap).
                    if (loose) {
                        // act.steal (G13): the source bars only, NOT the owner bars; the witness pre-check runs at arrival.
                        if (const char* why = a_cat == Category::Steal
                                ? Steal::LooseBarred(a_follower, ref, /*a_arrival*/ false)
                                : TheftGate::LooseBarred(a_follower, ref, ref->GetBaseObject() && ref->GetBaseObject()->Is(RE::FormType::Flora) ? TheftGate::Road::Flora : TheftGate::Road::Loose, /*a_arrival*/ false)) {
                            static std::unordered_set<RE::FormID> s_barLogged;
                            if (s_barLogged.size() > 4096) s_barLogged.clear();
                            if (s_barLogged.insert(ref->GetFormID()).second) {
                                auto* lb = ref->GetBaseObject();
                                spdlog::info("[loot] {:08X} cat={}: loose ref {:08X} ('{}' {:08X}) SKIPPED -- {}",
                                             a_follower->GetFormID(), CatName(a_cat), ref->GetFormID(),
                                             ref->GetDisplayFullName() ? ref->GetDisplayFullName() : "?",
                                             lb ? lb->GetFormID() : 0u, why);
                            }
                            ++dOffLimits;
                            return RE::BSContainer::ForEachResult::kContinue;
                        }
                    }

                    // #66 (the reported bug): LOTD drop-off / income / sell boxes
                    // in TOWNS and INNS -- ALWAYS skipped, regardless of the
                    // player-home toggle (they sit in ordinary public cells, so
                    // they'd otherwise be fair game). Matched by container base
                    // (IsLOTDDropOff); inert if LOTD is not installed.
                    if (!loose && IsLOTDDropOff(ref)) {
                        ++dOffLimits;
                        return RE::BSContainer::ForEachResult::kContinue;
                    }
                    // A FACTION'S VENDOR / STOLEN-GOODS / EVIDENCE CONTAINER (batch L crime
                    // safety): a vendor chest is unowned in the data, so the ownership bars
                    // below miss it (IsFactionServiceContainer, LootTake.cpp).
                    // Unconditional; logged once per container per load.
                    if (!loose && IsFactionServiceContainer(ref)) {
                        ++dOffLimits;
                        return RE::BSContainer::ForEachResult::kContinue;
                    }
                    // #66 (home storage): also skip containers in the player's OWN
                    // space -- LOTD museum halls + every vanilla/Hearthfire/mod
                    // player home (RefInPlayerStorage: LocTypePlayerHouse location
                    // or player/PlayerFaction-owned cell). CONTAINER-only: a corpse
                    // in a home is still fair loot, and the ref-level GetOwner() bar
                    // below never fires on these (ref-unowned). This half IS gated
                    // by bLootInPlayerHomes, so a player who wants followers tidying
                    // their own chests still can (the town/inn boxes above are not).
                    // LOTD (Category::Museum): the museum's own halls and every player
                    // storage are off limits UNCONDITIONALLY -- a relic hunt never takes
                    // from the player's own chests, whatever bLootInPlayerHomes says.
                    if (!loose && (a_cat == Category::Museum || !Config::g_lootInPlayerHomes.load())) {
                        auto* cbase = ref->GetBaseObject();
                        if (cbase && cbase->Is(RE::FormType::Container) && RefInPlayerStorage(ref)) {
                            ++dOffLimits;
                            return RE::BSContainer::ForEachResult::kContinue;
                        }
                    }

                    // OWNERSHIP IS ABSOLUTE (#22e). IsOffLimits() is ONLY a crime
                    // check (IsCrimeToActivate) -- and taking from a PLAYER-owned
                    // chest is not a crime, so it would sail through and let a
                    // follower drain the player's own storage. Check GetOwner()
                    // first (any explicit owner, including the player), then keep
                    // IsOffLimits() as the second bar for cell-owned/no-owner
                    // crime cases. No delay or waiver overrides this.
                    // batch L: act.steal (loose, checked by Steal::LooseBarred above) is a deliberate exception, and so is act.pick_locks on a
                    // LOCKED, owned, non-door chest (Q-L-6, marth 2026-11-12): it goes to Lockpick::Admit below, which admits it only through
                    // Steal::OwnedChestBarred + Steal::Check, and its contents are taken by the steal road, never the loot rules.
                    const bool pickOwned = a_cat == Category::PickLocks && ref->IsLocked() && Steal::IsOwnedChest(ref) && !Lockpick::IsDoor(ref);
                    if (auto* owner = (a_cat == Category::Steal || pickOwned) ? nullptr : ref->GetOwner()) {
                        ++dOwned;
                        // REGRESSION GUARD [ownprobe]: the soak proved every owned drop
                        // was a shop/faction container -- but a KILLED corpse must never
                        // read as owned (that would silently eat combat loot). Log ONLY
                        // that anomaly (dead actor), rate-limited -- silent normally.
                        if (auto* act = ref->As<RE::Actor>(); act && act->IsDead()) {
                            static std::unordered_map<RE::FormID, Clock::time_point> s_nextOP;
                            auto& op = s_nextOP[ref->GetFormID()];
                            if (op.time_since_epoch().count() == 0 || a_now >= op) {
                                op = a_now + std::chrono::seconds(20);
                                spdlog::info("[ownprobe] {:08X} CORPSE {:08X} dropped as OWNED (owner {:08X}) "
                                             "-- ownership gate may be eating combat loot",
                                             a_follower->GetFormID(), ref->GetFormID(), owner->GetFormID());
                            }
                        }
                        return RE::BSContainer::ForEachResult::kContinue;
                    }
                    if (a_cat != Category::Steal && !pickOwned && ref->IsOffLimits()) { ++dOffLimits; return RE::BSContainer::ForEachResult::kContinue; }
                    // Locked -- UNLESS the lockpick judge admits it (LP-M1,
                    // logistics/Lockpick.cpp): the excursion then picks it on
                    // arrival before any transfer. Owned locks are already barred above
                    // (act.pick_locks alone may admit one, through Steal::Check inside Admit: pickOwned).
                    if (ref->IsLocked()) {
                        bool witnessPending = false;
                        if (!Lockpick::Admit(a_follower, ref, a_now, pickOwned, &witnessPending)) {
                            ++dLocked; return RE::BSContainer::ForEachResult::kContinue;   // pending: no verdict yet, skipped this scan, asked again next scan
                        }
                    }
                    // act.pick_locks on a chest nobody can see into is a wasted walk: it must hold something, and it must not be
                    // owned by anyone unless the lock judge admitted it (a locked chest passed Admit just above; an unlocked one was skipped).
                    // (INVARIANTS #84: the chest's main-built snapshot. Not yet = not a candidate THIS scan, asked for, judged again next scan.)
                    if (a_cat == Category::PickLocks) {
                        const auto chestInv = InvSnap::Items(ref);
                        if (!chestInv) { TheftGate::NoteInventoryNotYet(a_follower, ref); ++dEmpty; return RE::BSContainer::ForEachResult::kContinue; }
                        if (chestInv.empty()) { ++dEmpty; return RE::BSContainer::ForEachResult::kContinue; }
                    }
                    // PARTY-WIDE GUARD BAR (L1, 2026-11-17): a corpse a guard barred at arrival is no candidate for ANY follower while the bar holds.
                    if (!loose && ref->As<RE::Actor>() && TheftGate::CorpseBarred(a_follower, ref, a_now)) { return RE::BSContainer::ForEachResult::kContinue; }
                    // Beyond the confidence leash from the player -- too far for
                    // this follower's nerve right now. This is the invisible
                    // string: the same corpse is in-reach when they feel safe and
                    // out-of-reach when they do not.
                    //
                    // EXCEPT what is already at the follower's OWN feet (#30): the
                    // leash bounds how far he TRAVELS from you, not what he grabs
                    // where he already stands. A follower out looting a corpse that
                    // WAS in leash would otherwise ignore a potion beside it that
                    // sits a hair past the player-bubble -- the "found the potion
                    // right in front of him only after several runs" report. If
                    // he's within arrival distance of the ref, no excursion is
                    // needed, so the leash does not apply.
                    if (playerPos.GetDistance(ref->GetPosition()) > leash &&
                        a_follower->GetPosition().GetDistance(ref->GetPosition()) > kArrivalDist) {
                        ++dLeash; return RE::BSContainer::ForEachResult::kContinue;
                    }
                    // MUST HOLD WHAT WE WANT. A read-only peek: never make him walk
                    // to a body that hasn't got the category this gambit is looting
                    // (marth). This is the biggest cut -- a fight leaves many
                    // corpses, few with the one thing (e.g. arrows) he's after --
                    // and it kills the "walk to an empty barrel and stall" trips.
                    // A LOOSE ref (route 2b) IS the loot -- it has no inventory
                    // for HasLoot to peek, so the gate does not apply.
                    if (!loose && a_cat != Category::PickLocks && !HasLoot(a_follower, ref, a_cat, a_potionWant)) {
                        ++dEmpty; return RE::BSContainer::ForEachResult::kContinue;
                    }

                    // CLAIM-AND-RELEASE (dibs redesign) -- factored into TierReleased
                    // so the arm's-reach StripCorpse honours the SAME per-tier grace
                    // (#2). Eligibility is per value-tier and releases on EVIDENCE
                    // ABOUT THE PLAYER (near/departed/abandon), not a wall
                    // clock; Free tiers (ammo/potions/lockpicks) release at once. The
                    // accrual it runs is idempotent-per-tick (a_now dedupe), so this
                    // scan drives it exactly as the inline version did.
                    if (TierReleased(a_cat, ref, playerPos, a_now)) {
                        // Outside a town the guard bar applies per candidate: only a waived (unowned) corpse passes it.
                        if (guardSeen && !(ref->As<RE::Actor>() && ref->IsDead() && TheftGate::CorpseGuardWaived(a_follower, ref))) {
                            ++dGuard;   // counted, never silent (field 11-17c F1: 1200+ candidates vanished here in a guardless fort)
                            return RE::BSContainer::ForEachResult::kContinue;
                        }
                        candidates.push_back(ref->GetHandle());
                    }
                    else ++dNotYet;
                    return RE::BSContainer::ForEachResult::kContinue;
                };
            // ONE CELL WALK PER FOLLOWER PER EVALUATION (perf, marth: "performance drops and stutters during looting"). The gambit table calls
            // LootNearby once per category inside ONE service tick (same follower, same a_now), and each call used to re-walk every attached
            // cell's whole reference list (~150 refs in range, 6-7 categories, ~3 ms a follower). The walk's RESULT -- the ordered in-range ref
            // handles per cell -- does not depend on the category, so it is taken once and replayed through the SAME scanOne (every category keeps
            // its own filters, order, cap and counters: same refs in the same order, so the same candidates). Worker-only, like every other
            // static here. The key is exact (follower, a_now, origin, radius, the cell set); any miss re-walks as before.
            {
                struct WalkSnap {
                    Clock::time_point now{}; RE::NiPoint3 origin{}; float radius = 0.0f; int nCells = 0;
                    RE::TESObjectCELL* cells[3]{};
                    std::vector<RE::ObjectRefHandle> refs[3];
                    bool have = false;
                };
                static std::unordered_map<RE::FormID, WalkSnap> s_walk;
                if (s_walk.size() > 32) s_walk.clear();
                auto& snap = s_walk[a_follower->GetFormID()];
                bool hit = snap.have && snap.now == a_now && snap.radius == kLootRadius && snap.nCells == nCells &&
                           snap.origin.x == origin.x && snap.origin.y == origin.y && snap.origin.z == origin.z;
                for (int ci = 0; hit && ci < nCells; ++ci) hit = snap.cells[ci] == cells[ci];
                if (!hit) {
                    snap.have = false;
                    for (int ci = 0; ci < nCells; ++ci) {
                        snap.refs[ci].clear();
                        auto& out = snap.refs[ci];
                        cells[ci]->ForEachReferenceInRange(origin, kLootRadius, [&out](RE::TESObjectREFR* a_r) {
                            if (a_r) out.push_back(a_r->GetHandle());
                            return RE::BSContainer::ForEachResult::kContinue;
                        });
                        snap.cells[ci] = cells[ci];
                    }
                    snap.now = a_now; snap.origin = origin; snap.radius = kLootRadius; snap.nCells = nCells; snap.have = true;
                }
                for (int ci = 0; ci < nCells; ++ci) {
                    for (const auto& rh : snap.refs[ci]) {
                        auto rp = rh.get();   // a ref that has since unloaded resolves to null and is skipped (it would not have been walked either)
                        if (!rp) continue;
                        if (scanOne(rp.get()) == RE::BSContainer::ForEachResult::kStop) break;
                    }
                    if (candidates.size() >= kMaxCandidates) break;   // cap hit mid-set
                }
            }

            // One diagnostic line per follower PER CATEGORY per ~10 s, so the walk
            // composition is visible without flooding the ~1 s tick. Keyed by
            // (follower, category) -- a shared key would hide every category but
            // the first scanned in the window, which is exactly what made "he
            // never loots arrows" un-diagnosable (the arrow scan's empty=N never
            // reached the log). cat= names which scan this line is.
            {
                static std::unordered_map<std::uint64_t, Clock::time_point> s_nextWalkLog;
                const auto key = (static_cast<std::uint64_t>(a_follower->GetFormID()) << 8)
                               | static_cast<std::uint64_t>(a_cat);
                auto& nxt = s_nextWalkLog[key];
                if (nxt.time_since_epoch().count() == 0 || a_now >= nxt) {
                    nxt = a_now + std::chrono::seconds(10);
                    // busy = candidates a teammate's slot is already walking to (the act loop skips them, TargetedByOtherSlot)
                    int busy = 0;
                    for (auto& bh : candidates)
                        if (auto bp = bh.get(); bp && origin.GetDistance(bp->GetPosition()) > kArrivalDist &&
                                                TargetedByOtherSlot(bp->GetFormID(), a_follower->GetFormID())) ++busy;
                    // Include the follower's OWN state so a "3 eligible but
                    // nothing looted" is unambiguous -- an eligible corpse yields
                    // nothing if it simply does not hold the thing the winning
                    // rule wants (arrows, or the specific potion).
                    spdlog::info("[loot] {:08X} cat={} r={:.0f} leash={:.0f}: {} refs, {} lootable, {} eligible "
                                 "(dropped owned={} offlimits={} locked={} waiting={} farleash={} empty={} busy={} guard={}{}) | self arrows={} bolts={} "
                                 "potH={} potS={} potM={}",
                                 a_follower->GetFormID(), CatName(a_cat), kLootRadius, leash, dRefs, dLootable,
                                 (int)candidates.size(), dOwned, dOffLimits, dLocked, dNotYet, dLeash, dEmpty, busy, dGuard, guardPending ? "(pending)" : "",
                                 ArrowCount(a_follower), BoltCount(a_follower),
                                 CountPotions(a_follower, RE::ActorValue::kHealth),
                                 CountPotions(a_follower, RE::ActorValue::kStamina),
                                 CountPotions(a_follower, RE::ActorValue::kMagicka));
                }
            }
            if (dTownBarred > 0 && townBars) {   // run 5 R2: one line per suppression decision, at most every 30 s per follower
                static std::unordered_map<RE::FormID, Clock::time_point> s_nextTownBar;
                auto& nxt = s_nextTownBar[a_follower->GetFormID()];
                if (nxt.time_since_epoch().count() == 0 || a_now >= nxt) {
                    nxt = a_now + std::chrono::seconds(30);
                    const char* tn = townBars->GetName();
                    spdlog::info("[loot] {:08X} cat={}: {} container(s) in range NOT looted -- container excursions are suppressed in an errand town ('{}'), except LOTD museum loot",
                                 a_follower->GetFormID(), CatName(a_cat), dTownBarred, tn && *tn ? tn : "?");
                }
            }

            // REACHABLE FIRST, THEN CLOSEST (unified loot-failure model, marth):
            // a target that recently FAILED to path is DEPRIORITIZED, not
            // removed -- it sorts to the BACK (body or loose item alike), and
            // within each group closest-first, so the follower clears every
            // easy target before circling back to a path-troubled one (by which
            // time its grown grab radius usually lets it be taken from range).
            // An unresolvable handle sorts last. (Bounded at kMaxCandidates=48.)
            // Keys snapshotted ONCE, plus the loot-M1 actor-block reorder tiers:
            // SortLootCandidates, Logistics_internal.h (review R1: a mid-sort gate
            // erase can no longer flip a key between comparisons).
            SortLootCandidates(candidates, a_follower, origin, a_now);

            // CHURN GUARD (#48): never ARM a new excursion the release gate
            // (the excursion driver's x1.15 "left leash" margin) would kill on
            // the very next tick. The arm gate below measures the CORPSE to the
            // player, the release gate measures the FOLLOWER -- so a follower
            // parked past the leash would arm toward an in-leash corpse, be
            // judged "left leash", release (evicting into the actor alias),
            // then re-arm ~1/sec (deck: 5x in 8s, each eviction ejecting the
            // player from furniture pre-marker). Arm's-reach grabs are
            // unaffected -- they need no travel, so they are outside this guard.
            const bool followerBeyondLeash =
                origin.GetDistance(playerPos) > leashView.release;   // leash x1.15, teleport-capped

            // Act after the walk. Re-resolve each handle at act time (#2). Perf
            // pass: an IN-REACH source is drained in place (StripCorpse -- every
            // wanted category, dibs-gated) and the loop KEEPS GOING, so all loot
            // already within arm's reach clears in this one tick (bounded by
            // kMaxCandidates=48 + physical reach). Movement-class actions (arming
            // or retargeting a walk) still end the tick -- one DISPATCH per tick
            // (§4.8.3); only the in-place mutations batch.
            int drained = 0;   // in-reach sources drained this tick (normal mode)
            for (auto& h : candidates) {
                auto ptr = h.get();
                auto* ref = ptr.get();
                if (!ref) continue;
                const RE::FormID rid = ref->GetFormID();

                // CLAIM MUTATION BAR (#22g / #22g-QL): never take from a source
                // the player is CONSIDERING right now -- a vanilla ContainerMenu
                // OR (QuickLoot list) the crosshair on it. Mutating it would yank
                // an item out from under the menu/HUD the player is reading.
                if (PlayerIsConsidering(rid)) continue;

                const float df = origin.GetDistance(ref->GetPosition());

                // GROWN GRAB radius for this ref (stall cure): widens past
                // kArrivalDist with each path-fail so a body he can stand near
                // but never path the last gap to is taken from range. Loose
                // refs keep flat arm's reach (their acquire is a physical
                // Activate). A grab BEYOND plain arm's reach also honours the
                // player bubble -- never hoover a body you are standing over.
                const float grabR = LooseRef(ref) ? kArrivalDist : GrabRadiusFor(rid);
                // Clutter (arrows/bolts/lockpicks) is exempt from the bubble --
                // grabbed right under the player's feet, never deferred.
                const bool  grabOk = df <= kArrivalDist ||
                    (df <= grabR &&
                     (IsClutterCat(a_cat) ||
                      playerPos.GetDistance(ref->GetPosition()) > Config::g_playerBubble.load()));

                // ── EXCURSION MODE: the follower is already claimed (priority 60)
                // and driving a batch. The closest eligible candidate decides the
                // tick: within arm's reach -> grab it (a mutation); farther but
                // walkable -> RETARGET the excursion to it (movement, no release,
                // no turn-around). Do NOT start a new fill and do NOT release.
                if (a_mode == LootMode::kExcursion) {
                    // P7: excursion mode means this follower is already claimed, so
                    // a live slot must exist -- resolve it up front and drive it.
                    const int s = SlotIndexOf(a_follower->GetFormID());
                    if (s < 0) continue;   // no live slot: nothing to drive
                    TravelIntent& tr = g_travelSlots[s];
                    // A LOCKED ref (admitted by the lockpick judge) is never drained in
                    // place: it retargets like a loose ref, and the driver's ARRIVAL picks
                    // it first (LP-M1).
                    if (grabOk && !LooseRef(ref) && !ref->IsLocked()) {
                        // DRAIN IN PLACE (perf pass): he is on it (or within its
                        // grown grab radius), so take EVERYTHING his gambits want
                        // in this visit -- the same full strip the arrival path
                        // runs (every tier dibs-gated through TierReleased inside
                        // StripCorpse), not one category per tick.
                        bool leftWaiting = false;
                        const auto landN0 = TheftGate::GuardRefusalInfo().n;
                        const bool moved = g_svc
                            ? StripCorpse(a_follower, *g_svc, ref, a_now, &leftWaiting)
                            : LootHere(a_follower, ref, a_cat, a_potionWant);
                        if (const auto ga = TheftGate::GuardRefusalInfo(); ga.n != landN0 && ga.landing)
                            RearmForLanding(a_follower->GetFormID(), a_now);   // the landing hold refused part of it: retry soon
                        if (leftWaiting) g_scanSawWaiting = true;
                        if (moved) {
                            g_grabGrow.erase(rid);      // grabbed -> stale grow verdict
                            g_travelFailed.erase(rid);  // back to normal sort priority
                            return true;
                        }
                        continue;   // nothing takeable here yet -- try the next
                    }
                    // COMMIT TO THE CURRENT LEG. RETARGET (below) resets the
                    // no-progress tracker (progressAt), so re-picking the closest
                    // ref EVERY tick meant an unreachable leg never accumulated the
                    // kNoProgress stall that sticky-blocklists it -- both followers
                    // churned unreachable corpses forever (v0.8.31: pathSpeed=0,
                    // navdist<<dist, legs switching every 2-4 s < the 7 s timer).
                    // While already walking to a still-valid, not-yet-stalled
                    // target, do NOT retarget: let the Walking-phase arrival/stall
                    // logic finish this leg, THEN the scan picks the next. Arm's-
                    // reach grabs (above) still fire; only the churn is stopped.
                    if (tr.phase == TravelPhase::Walking) {
                        auto  tptr = tr.target.get();
                        auto* cur  = tptr.get();
                        if (cur && !cur->IsDisabled() && !cur->IsMarkedForDeletion() &&
                            !TravelFailedRecently(cur->GetFormID(), a_now) &&
                            a_now - tr.progressAt <= kNoProgress)
                            return false;   // stay the course
                    }
                    // A LOOSE ref (route 2b) falls through to RETARGET even at
                    // arm's reach: the acquire runs at the driver's ARRIVAL
                    // (Activate dispatch), never as an in-place transfer here.
                    if (!Config::g_lootTravel.load())                              continue;
                    if (df > walkLimit)                                           continue;
                    // WALK-only anti-churn commit: never re-WALK a target inside
                    // its fail cooldown -- Retarget/Fill reset the no-progress
                    // clock, so an instant re-walk would defeat the stall verdict
                    // (the frozen-Erik loop). The unified failure model still
                    // keeps the ref IN THE RUNNING: it sorts to the back, and the
                    // in-range grown-grab path above never consults this list.
                    if (TravelFailedRecently(rid, a_now))                          continue;
                    // N2: an item an ACTOR / no-ground block deferred THIS tick is not re-dispatched this tick (a lone candidate was retargeted at
                    // once, so the reorder reordered nothing). Next tick it is his again, tier 2.
                    if (auto dd = g_actorDefer.find(a_follower->GetFormID()); dd != g_actorDefer.end() && dd->second.item == rid && dd->second.at == a_now) continue;
                    // ONE FOLLOWER PER TARGET: another follower's slot is already walking to it (no blocklist; it frees when that leg ends).
                    if (df > kArrivalDist && TargetedByOtherSlot(rid, a_follower->GetFormID())) continue;
                    // Clutter is exempt from the bubble (IsClutterCat, above).
                    if (!IsClutterCat(a_cat) &&
                        playerPos.GetDistance(ref->GetPosition())
                            <= Config::g_playerBubble.load())                      continue;
                    // OFF-NAVMESH GATE: if no navmesh is near the ref, the Travel
                    // package can't build a path and he'd freeze -- skip + blocklist
                    // (25s LRU, so the scan isn't re-run) BEFORE dispatch.
                    // TRANSIENT ONLY (stall-bug fix): this is a pre-dispatch
                    // HEURISTIC -- nearest-VERTEX misjudges stairs/rubble/body-
                    // piles -- and it used to accrue a stall strike, so two ticks
                    // of false verdict 5-min-stickied reachable loot (the
                    // "follower stands idle among corpses" stall). Never sticky
                    // a ref no walk was ever attempted at; the idle reassess
                    // wipes this transient block, so it re-tries once he moves.
                    // Each verdict also GROWS the ref's from-range grab radius
                    // (NotePathFail), so the usual cure is a later-tick hoover,
                    // not a retry of the walk.
                    if (NavmeshReach(a_follower, ref) > Config::g_navmeshGate.load()) {
                        MarkTravelFailed(rid, a_now, "off-navmesh (no mesh near it)");   // off-navmesh -> transient only
                        NotePathFail(rid);              // -> widen its grab radius
                        spdlog::info("[loot] {:08X}: {:08X} off-navmesh -- skipped (no path to it)",
                                     a_follower->GetFormID(), rid);
                        continue;
                    }
                    // CONNECTIVITY (LoreRim round 2): mesh near the ref is not mesh CONNECTED to the
                    // follower. Island = proven disconnected in the decoded navmesh graph (LootReach.cpp);
                    // skipped like the gate above (transient + grown grab), logged ONCE per ref.
                    if (NavConnected(a_follower, ref) == NavConn::Island) {
                        MarkTravelFailed(rid, a_now, "navmesh island (no connected path)");
                        NotePathFail(rid);
                        if (NoteUnreachableOnce(rid))
                            spdlog::info("[loot] {:08X}: {:08X} UNREACHABLE (navmesh island, no connected path) -- skipped",
                                         a_follower->GetFormID(), rid);
                        continue;
                    }
                    // TOWN DOOR RULE (marth 2026-11-02): no walk into an interior cell whose doors are all locked (the trespass is the player's bounty).
                    bool doorPending = false;   // the exterior door read was just posted: skip the candidate this tick, not a failure
                    if (Errand::Rest::TownWalkBarredByLock(a_follower, ref, "loot target", &doorPending)) { if (!doorPending) MarkTravelFailed(rid, a_now, "town door rule (every door locked)"); continue; }
                    // ROAD CHOICE, LEG BOUNDARY (A/B). A leg in flight FINISHES ON THE
                    // ROAD IT STARTED: the decision is the live ch.19 leg itself
                    // (APMF-side truth, one record per slot), never the switch, so a
                    // mid-excursion flip cannot split a slot. Road 2 re-points in place.
                    if (RetargetExcursionLeg(a_follower, s, ref, a_cat, a_potionWant, df, a_now))
                        return true;   // new leg -- the excursion continues at 60
                    continue;
                }

                // ── NORMAL MODE: START an excursion by walking to a far corpse,
                // or transfer one within arm's reach. A LOOSE ref (route 2b)
                // takes the excursion path REGARDLESS of distance -- there is no
                // in-place transfer for it, the acquire is the driver's arrival
                // Activate -- so it must claim/walk even from arm's reach.
                // A LOCKED ref (admitted by the lockpick judge) takes the excursion
                // path at any distance too: its pick runs at the driver's ARRIVAL
                // (LP-M1), never as an in-place transfer.
                if ((!grabOk || LooseRef(ref) || ref->IsLocked()) && Config::g_lootTravel.load()) {
                    // Already drained in-reach loot this tick: that WAS the
                    // action. Candidates are closest-first, so everything in
                    // reach came before this far/loose one; arming a walk on
                    // top would stack a movement dispatch onto the mutations.
                    // The next tick's scan arms the excursion.
                    if (drained > 0) return true;
                    // CHURN GUARD (#48, computed above): he's already past the
                    // release margin -- an arm now dies "left leash" next tick.
                    // Skip the candidate entirely: it is far (or loose), so
                    // there is no in-place transfer to fall through to.
                    if (followerBeyondLeash) continue;
                    // Too far to WALK without abandoning the player -- leave it
                    // (following brings them closer later; also fairer to you).
                    if (df > walkLimit) continue;
                    // WALK-only anti-churn commit (see the excursion path note):
                    // no re-walk inside the fail cooldown; the ref still sorts
                    // last (not skipped) and the grown grab never checks this.
                    if (TravelFailedRecently(rid, a_now)) continue;
                    // ONE FOLLOWER PER TARGET (see the excursion path): a teammate's slot is already walking to it.
                    if (df > kArrivalDist && TargetedByOtherSlot(rid, a_follower->GetFormID())) continue;
                    // CONVERGENCE YIELD: never walk to loot the player is right
                    // next to -- you win the race for the corpse you're heading to.
                    // Clutter is exempt from the bubble (IsClutterCat, above).
                    if (!IsClutterCat(a_cat) &&
                        playerPos.GetDistance(ref->GetPosition()) <= Config::g_playerBubble.load())
                        continue;
                    // P7: claim the first FREE slot; skip if all are busy.
                    const int s = FreeSlotIndex();
                    if (s < 0) continue;
                    // OFF-NAVMESH GATE (see the excursion path): no mesh near the
                    // ref -> no path -> freeze. Skip + blocklist before dispatch.
                    // TRANSIENT ONLY -- a pre-dispatch heuristic never earns a
                    // sticky strike (see the excursion-path note); it GROWS the
                    // ref's from-range grab radius instead.
                    if (NavmeshReach(a_follower, ref) > Config::g_navmeshGate.load()) {
                        MarkTravelFailed(rid, a_now, "off-navmesh (no mesh near it)");   // off-navmesh -> transient only
                        NotePathFail(rid);              // -> widen its grab radius
                        spdlog::info("[loot] {:08X}: {:08X} off-navmesh -- skipped (no path to it)",
                                     a_follower->GetFormID(), rid);
                        continue;
                    }
                    // CONNECTIVITY (LoreRim round 2): mesh near the ref is not mesh CONNECTED to the
                    // follower. Island = proven disconnected in the decoded navmesh graph (LootReach.cpp);
                    // skipped like the gate above (transient + grown grab), logged ONCE per ref.
                    if (NavConnected(a_follower, ref) == NavConn::Island) {
                        MarkTravelFailed(rid, a_now, "navmesh island (no connected path)");
                        NotePathFail(rid);
                        if (NoteUnreachableOnce(rid))
                            spdlog::info("[loot] {:08X}: {:08X} UNREACHABLE (navmesh island, no connected path) -- skipped",
                                         a_follower->GetFormID(), rid);
                        continue;
                    }
                    // TOWN DOOR RULE (marth 2026-11-02): see the leg-boundary note above.
                    bool doorPending = false;   // the exterior door read was just posted: skip the candidate this tick, not a failure
                    if (Errand::Rest::TownWalkBarredByLock(a_follower, ref, "loot target", &doorPending)) { if (!doorPending) MarkTravelFailed(rid, a_now, "town door rule (every door locked)"); continue; }
                    // ROAD CHOICE, EXCURSION START (A/B). The switch is read ONCE,
                    // here, at the only edge that starts an excursion; everything after
                    // follows the road that took. ROAD 2 claims ch.19 kIntent_Travel
                    // with the loot ref as the destination and NEVER calls
                    // LootTravelFill, so MFO's own package is never pointed and
                    // APMFBridge::OfferPackage is never called for this excursion --
                    // exactly ONE ch.9 package-offer claim exists for this follower
                    // either way (on road 2, APMF's own internal one at MFO's basis),
                    // never two. IsAPMFTravelHeld guards the one ordering that could
                    // stack them: a slot still flagged APMF-routed from a previous
                    // excursion holds a live MFO ch.9 offer, so it stays on road 1.
                    // RETREAT PRECEDENCE is re-checked here: on road 1 that guard is
                    // inside LootTravelFill, which road 2 never calls.
                    // A REFUSED ch.19 claim (APMF absent/pre-v10, APMF.esl missing,
                    // [Travel] bTravel=0, VR, all 8 APMF travel slots busy) falls back
                    // to road 1 for THIS excursion and says so: a refusal means APMF
                    // will do nothing at all. That is the ONLY fallback -- a road-1
                    // FAILURE still fails closed as today, and so does a road-2 one.
                    bool travelTook = false;
                    if (Config::g_lootTravelViaApmfTravel.load() &&
                        !Packages::IsAPMFTravelHeld(s) &&
                        !Packages::IsRetreating(a_follower->GetFormID()))
                        travelTook = APMFBridge::ClaimLootTravel(a_follower->GetFormID(), rid, s,
                                                                 kCh19LootArrivalRadius);
                    if (!travelTook) {
                        travelTook = Packages::LootTravelFill(a_follower, ref, s);
                        if (travelTook)
                            spdlog::info("[loot-road] {:08X}: DISPATCH road=MFOPKG dest={:08X} slot={} "
                                         "radius={:.0f} handle=-",
                                         a_follower->GetFormID(), rid, s, 128.0f);
                    }
                    if (travelTook)   // 11-17g: guard answer prefetched at dispatch (PEEK), cached before he arrives
                        (void)TheftGate::GuardCheck(a_follower, ref, LooseRef(ref) ? TheftGate::Road::Loose : TheftGate::Road::Corpse, false, /*a_peek*/ true);
                    if (travelTook) {
                        g_travelSlots[s].active    = true;
                        g_travelSlots[s].follower  = a_follower->GetFormID();
                        g_travelSlots[s].target    = ref->GetHandle();
                        g_travelSlots[s].cat       = a_cat;
                        g_travelSlots[s].want      = a_potionWant;
                        g_travelSlots[s].deadline  = TravelDeadline(df, a_now);
                        g_travelSlots[s].phase     = TravelPhase::Walking;
                        g_travelSlots[s].startTime = a_now;   // excursion begins now
                        g_travelSlots[s].lastPos    = origin;  // reset no-progress tracker
                        g_travelSlots[s].progressAt = a_now;
                        g_travelSlots[s].stolenSince = {};     // slots are reused -- clear stale episode
                        // Slots are reused -- clear the stale engagement observation too,
                        // or a new dispatch inherits the previous excursion's verdict.
                        g_travelSlots[s].legEngaged        = false;
                        g_travelSlots[s].legStart          = a_now;
                        g_travelSlots[s].nextLegPkgDiag    = {};
                        return true;   // committed to the walk; transfer on arrival
                    }
                    // Travel UNAVAILABLE (off AE, records unresolved, quest not
                    // running) -- fall through to the arm's-reach transfer below
                    // rather than never looting this candidate (the SE fallback).
                }

                // Corpse/container within (grown) reach: DRAIN it -- every
                // category his gambits want (StripCorpse; each tier still
                // dibs-gated through TierReleased), then keep going to the next
                // in-reach source. A far/loose ref that fell through here
                // (travel unavailable -- the SE fallback) keeps the old
                // one-transfer-per-tick shape.
                if (grabOk && !LooseRef(ref) && g_svc) {
                    const auto landN0 = TheftGate::GuardRefusalInfo().n;
                    const bool stripped = StripCorpse(a_follower, *g_svc, ref, a_now, nullptr);
                    if (const auto ga = TheftGate::GuardRefusalInfo(); ga.n != landN0 && ga.landing)
                        RearmForLanding(a_follower->GetFormID(), a_now);   // the landing hold refused part of it: retry soon
                    if (stripped) {
                        ++drained;
                        g_grabGrow.erase(rid);      // grabbed -> stale grow verdict
                        g_travelFailed.erase(rid);  // back to normal sort priority
                    }
                    continue;
                }
                if (LootHere(a_follower, ref, a_cat, a_potionWant)) return true;
            }
            if (drained > 0) {
                if (drained > 1)
                    spdlog::info("[loot] {:08X}: drained {} in-reach sources in one tick",
                                 a_follower->GetFormID(), drained);
                return true;
            }
            // SKIP-REASON DIAGNOSTIC (v0.8.36). Nothing acted this tick even though
            // the scan collected candidates -- recompute WHY the CLOSEST eligible
            // body was passed over, so "loot efficiency is bad" is a measured fact,
            // not a guess (marth: Eric found the potion in front of him only after
            // several runs). Rate-limited per (follower,cat) 10 s, mirroring the scan
            // log. The committed-to-leg early-out (return false while Walking) never
            // reaches here, so this fires only on a genuine no-op tick.
            if (!candidates.empty()) {
                static std::unordered_map<std::uint64_t, Clock::time_point> s_nextSkipLog;
                const auto key = (static_cast<std::uint64_t>(a_follower->GetFormID()) << 8)
                               | static_cast<std::uint64_t>(a_cat);
                auto& nxt = s_nextSkipLog[key];
                if (nxt.time_since_epoch().count() == 0 || a_now >= nxt) {
                    nxt = a_now + std::chrono::seconds(10);
                    auto p0 = candidates.front().get();
                    if (auto* r0 = p0.get()) {
                        const auto  r0id = r0->GetFormID();
                        const float dF   = origin.GetDistance(r0->GetPosition());
                        const float dP   = playerPos.GetDistance(r0->GetPosition());
                        spdlog::info("[lootskip] {:08X} cat={} closest={:08X} distF={:.0f} distPlayer={:.0f} "
                                     "walkLimit={:.0f} | considering={} bubble={}(<{:.0f}) blocklist={} "
                                     "aliasBusy={} navdist={:.0f}(gate {:.0f})",
                                     a_follower->GetFormID(), CatName(a_cat), r0id, dF, dP, walkLimit,
                                     PlayerIsConsidering(r0id),
                                     // Clutter is bubble-exempt (IsClutterCat) --
                                     // report false/exempt so the log stays truthful.
                                     !IsClutterCat(a_cat) && dP <= Config::g_playerBubble.load(),
                                     Config::g_playerBubble.load(),
                                     TravelFailedRecently(r0id, a_now),
                                     (FreeSlotIndex() < 0 && SlotIndexOf(a_follower->GetFormID()) < 0),
                                     NavmeshReach(a_follower, r0), Config::g_navmeshGate.load());
                    }
                }
            }
            // Excursion Hold decision needs to know if loot is still WAITING on
            // the player's dibs (vs genuinely nothing left).
            if (a_mode == LootMode::kExcursion && dNotYet > 0) g_scanSawWaiting = true;
            // A PENDING guard answer dropped candidates unjudged: the batch is not empty (Service.cpp's Holding block keeps it, bounded).
            if (a_mode == LootMode::kExcursion && dGuard > 0 && guardPending) { g_scanSawWaiting = true; g_scanGuardPending = true; }
            return false;
        }

        // ARM'S-REACH FULL STRIP (marth: "he takes the body's gold but leaves its
        // Iron Arrow (9)"). On arrival the follower is standing ON the corpse, so
        // take EVERYTHING his gambits currently want in this ONE visit -- not just
        // the category the trip was for. Without this, a gold trip loots the gold,
        // marks the corpse DONE (blocklisted ~25s), then walks back to the player,
        // stranding the arrows/potions in a body now past arm's reach AND on the
        // blocklist -- exactly the 340u/382u arrow bodies in the deck test.
        //
        // Transfers straight from the KNOWN corpse (no world scan, no retarget).
        // The Evaluate walk means a category is taken only if its gambit CONDITION
        // is true right now (out of arrows, low on potions; gold's Always) -- #28,
        // never loot a thing the player's rules don't ask for. Wait ends the sweep
        // (the deliberate STOP gambit). Returns true if anything moved.
        bool StripCorpse(RE::Actor* a_follower, const FollowerState& a_state,
                         RE::TESObjectREFR* a_corpse, Clock::time_point a_now,
                         bool* a_leftWaiting, bool* a_guardHeld) {
            // INTERIM GUARD GATE (marth 2026-11-11, ClickUp 1dfcuabczbg): waiting, not done -- the body is revisited once no guard sees him.
            // ONE verdict per visit (TheftGate.cpp readAt): this outer check is the first read, the LootHere / Take gates below reuse it.
            // The refusal counter assumes EVERY inner gate in this function (LootHere / Take) keys on the corpse (a_corpse): a gate on another
            // key would still bump the thread's count and read as a hold on this body.
            // a_guardHeld = ONLY a Pending answer (the caller retries the arrival); a Seen answer keeps the body (leftWaiting) and the batch
            // moves on, the caller reads GuardRefusalInfo() for the log text.
            const auto refusalsBefore = TheftGate::GuardRefusalInfo().n;
            // CORPSE GUARD WAIVER (marth 2026-11-13): outside a town a corpse that carries no ownership is no theft, so no witness check (TheftGate::CorpseGuardWaived).
            if (!TheftGate::CorpseGuardWaived(a_follower, a_corpse) && TheftGate::GuardInterim(a_follower, a_corpse, TheftGate::Road::Corpse)) {
                if (a_leftWaiting) *a_leftWaiting = true;
                if (a_guardHeld && TheftGate::GuardRefusalInfo().state == TheftGate::GuardState::Pending) *a_guardHeld = true;
                return false;
            }
            bool moved = false, stopped = false;
            auto* pc = RE::PlayerCharacter::GetSingleton();
            const RE::NiPoint3 playerPos = pc ? pc->GetPosition() : a_follower->GetPosition();
            const bool iausLoot = IausLootOn(a_state);   // IAUS looting (logistics/LootNeed.cpp): it replaces his act.loot_* rows here
            bool iausDone = false;
            // The categories his inventory needs, best score first, under the SAME dibs gate and the same drain as the rows.
            const auto runIausStrip = [&]() {
                for (const Category cat : IausLootPlan(a_follower, a_state)) {
                    if (cat == Category::Steal) continue;   // thief-need steals LOOSE refs only (the scan / excursion road), never a corpse
                    if (!TierReleased(cat, a_corpse, playerPos, a_now)) {
                        if (a_leftWaiting) *a_leftWaiting = true;
                        continue;
                    }
                    int guard = (cat == Category::Equipment) ? 10 : 1;
                    while (guard-- > 0 && LootHere(a_follower, a_corpse, cat, RE::ActorValue::kNone)) { moved = true; IausLootInvDirty(); }
                }
            };
            for (int start = 0; ; ) {
                const auto choice = Eval::Evaluate(a_follower, a_state, Table::Logistics, start);
                if (choice.rank < 0) break;
                const auto& op = choice.actionOpcode;
                if (iausLoot && IsIausNeedLootOp(op)) {
                    if (!iausDone) { iausDone = true; runIausStrip(); }   // review F5: the IAUS pass sits at the first loot row's position
                    start = choice.rank + 1; continue;
                }
                Category cat = Category::Gold; RE::ActorValue want = RE::ActorValue::kNone;
                bool isLoot = true;
                if      (op == Vocab::kActLootArrows)         cat = Category::Arrows;
                else if (op == Vocab::kActLootBolts)          cat = Category::Bolts;
                else if (op == Vocab::kActLootPotions)      { cat = Category::Potions; }
                else if (op == Vocab::kActLootHealthPotion) { cat = Category::Potions; want = RE::ActorValue::kHealth;  }
                else if (op == Vocab::kActLootStaminaPotion){ cat = Category::Potions; want = RE::ActorValue::kStamina; }
                else if (op == Vocab::kActLootMagickaPotion){ cat = Category::Potions; want = RE::ActorValue::kMagicka; }
                else if (op == Vocab::kActLootEquipment)      cat = Category::Equipment;
                else if (op == Vocab::kActLootGold)           cat = Category::Gold;
                else if (op == Vocab::kActLootJewelry)        cat = Category::Jewelry;
                else if (op == Vocab::kActLootSoulGems)       cat = Category::SoulGems;
                else if (op == Vocab::kActLootLockpicks)      cat = Category::Lockpicks;
                else if (op == Vocab::kActLootIngredients)    cat = Category::Ingredients;
                else if (op == Vocab::kActLootValuables)      cat = Category::Valuables;
                else if (op == Vocab::kActLootMuseum)         cat = Category::Museum;   // LOTD (inert unless active)
                else if (op == Vocab::kActWait) { stopped = true; break; }   // user's STOP gambit ends the sweep
                else isLoot = false;
                if (isLoot) {
                    // CLAIM-AND-RELEASE parity with the scan (#2): a free-tier
                    // arm's-reach strip must not snatch a fresh kill's Gear/Valuables
                    // ahead of the player's dibs. Gate the non-free tiers by the SAME
                    // predicate LootNearby uses; if it's still the player's, leave it
                    // and flag WAITING so the caller does NOT mark the body DONE --
                    // the excursion linger revisits it once the claim releases.
                    if (!TierReleased(cat, a_corpse, playerPos, a_now)) {
                        if (a_leftWaiting) *a_leftWaiting = true;
                        start = choice.rank + 1;
                        continue;
                    }
                    // Equipment moves ONE piece per call (§4.3's shape) while the
                    // other categories take all they want internally -- but this
                    // visit is the corpse's LAST (it's marked DONE right after we
                    // return). One call stranded everything past the first take:
                    // a body with a better sword AND the bow the equip-ranged
                    // gambit needs (dual-primary) yielded only the sword, and the
                    // bow/cuirass sat blocklisted for 25 s or forever. Drain the
                    // category: each take raises the inventory-derived baseline
                    // (armor now baselines against carried pieces too, #3), so this
                    // terminates; the guard is belt-and-braces (2 weapon roles + 7
                    // armor slots).
                    int guard = (cat == Category::Equipment) ? 10 : 1;
                    while (guard-- > 0 && LootHere(a_follower, a_corpse, cat, want)) { moved = true; if (iausLoot) IausLootInvDirty(); }
                }
                start = choice.rank + 1;
            }
            // IAUS LOOTING: a table with no need-loot row reaches the pass here (a Wait rule ended the sweep: a deliberate STOP wins).
            if (!stopped && iausLoot && !iausDone) runIausStrip();
            // TOWN PHASE 2 R8 (marth: "regardless of gambits a follower will loot ... whats needed for town errand smithing"): both take roads
            // (the arm's-reach drain and the excursion arrival) come through here, and they only evaluate loot gambits, so the smithing
            // materials have their own pass: free tier, only the forms still on his want list. A Wait rule (stopped) wins.
            if (!stopped && Errand::Smith::WantsMaterials(a_follower))
                while (LootHere(a_follower, a_corpse, Category::SmithMats, RE::ActorValue::kNone)) moved = true;
            // A gate INSIDE this visit (LootHere / Take) refused: a guard hold, not an empty body. The caller must not mark it DONE.
            if (const auto gr = TheftGate::GuardRefusalInfo(); gr.n != refusalsBefore) {
                if (a_guardHeld && gr.state == TheftGate::GuardState::Pending) *a_guardHeld = true;
                if (a_leftWaiting) *a_leftWaiting = true;
            }
            return moved;
        }

        // A LEG BOUNDARY on an active excursion: run ONLY the follower's LOOT
        // gambits, in excursion mode, to grab an arm's-reach corpse or retarget
        // to the next walkable one. LOOT-ONLY (no drink/wait) so a leg boundary
        // never fires a second real action in the tick (the arrival transfer was
        // this tick's mutation; a retarget is movement). Returns true if it acted
        // (grabbed or retargeted). Sets g_scanSawWaiting via LootNearby.
        bool RunExcursionScan(RE::Actor* a_follower, const FollowerState& a_state,
                              Clock::time_point a_now) {
            g_scanSawWaiting = false;
            g_scanGuardPending = false;
            const bool iausLoot = IausLootOn(a_state);
            bool iausDone[2] = { false, false };   // per pass, like the rows: pass 0 = the plan minus the dibs-tier categories, pass 1 = whole
            const auto runIausExcursion = [&](bool a_restrictFree) {
                for (const Category cat : IausLootPlan(a_follower, a_state)) {
                    if (a_restrictFree && IsDibsTierCat(cat)) continue;
                    const IausStealScope stealScope(cat == Category::Steal);
                    if (LootNearby(a_follower, cat, a_now, RE::ActorValue::kNone, LootMode::kExcursion)) return true;
                }
                return false;
            };
            // LOOT RUN ORDERING (marth: no-dibs + closest first, dibs later in
            // the run). Pass 0 tries only free-tier categories, in gambit-table
            // order, so a leg boundary always grabs/retargets to what's
            // immediately available before ever considering a dibs-gated
            // category; pass 1 is the original unrestricted walk (a released
            // dibs item still retargets to normally once nothing free-tier hit).
            for (int pass = 0; pass < 2; ++pass) {
            const bool restrictFree = (pass == 0);
            for (int start = 0; ; ) {
                const auto choice = Eval::Evaluate(a_follower, a_state, Table::Logistics, start);
                if (choice.rank < 0) break;
                const auto& op = choice.actionOpcode;
                if (iausLoot && IsIausNeedLootOp(op)) {
                    if (!iausDone[pass]) {   // review F5: the IAUS pass sits at the first need-loot row's position
                        iausDone[pass] = true;
                        if (runIausExcursion(restrictFree)) return true;
                    }
                    start = choice.rank + 1; continue;
                }
                if (restrictFree && IsDibsTierLootOp(op)) {
                    start = choice.rank + 1; continue;   // dibs-tier: defer to pass 1
                }
                bool acted = false, isLoot = true;
                if      (op == Vocab::kActLootArrows)         acted = LootNearby(a_follower, Category::Arrows,  a_now, RE::ActorValue::kNone,    LootMode::kExcursion);
                else if (op == Vocab::kActLootBolts)          acted = LootNearby(a_follower, Category::Bolts,   a_now, RE::ActorValue::kNone,    LootMode::kExcursion);
                else if (op == Vocab::kActLootPotions)        acted = LootNearby(a_follower, Category::Potions, a_now, RE::ActorValue::kNone,    LootMode::kExcursion);
                else if (op == Vocab::kActLootHealthPotion)   acted = LootNearby(a_follower, Category::Potions, a_now, RE::ActorValue::kHealth,  LootMode::kExcursion);
                else if (op == Vocab::kActLootStaminaPotion)  acted = LootNearby(a_follower, Category::Potions, a_now, RE::ActorValue::kStamina, LootMode::kExcursion);
                else if (op == Vocab::kActLootMagickaPotion)  acted = LootNearby(a_follower, Category::Potions, a_now, RE::ActorValue::kMagicka, LootMode::kExcursion);
                else if (op == Vocab::kActLootEquipment)      acted = LootNearby(a_follower, Category::Equipment, a_now, RE::ActorValue::kNone,  LootMode::kExcursion);
                else if (op == Vocab::kActLootGold)           acted = LootNearby(a_follower, Category::Gold,    a_now, RE::ActorValue::kNone,    LootMode::kExcursion);
                else if (op == Vocab::kActLootJewelry)        acted = LootNearby(a_follower, Category::Jewelry, a_now, RE::ActorValue::kNone,    LootMode::kExcursion);
                else if (op == Vocab::kActLootSoulGems)       acted = LootNearby(a_follower, Category::SoulGems, a_now, RE::ActorValue::kNone,   LootMode::kExcursion);
                else if (op == Vocab::kActLootLockpicks)      acted = LootNearby(a_follower, Category::Lockpicks, a_now, RE::ActorValue::kNone,  LootMode::kExcursion);
                else if (op == Vocab::kActLootIngredients)    acted = LootNearby(a_follower, Category::Ingredients, a_now, RE::ActorValue::kNone, LootMode::kExcursion);
                else if (op == Vocab::kActLootValuables)      acted = LootNearby(a_follower, Category::Valuables, a_now, RE::ActorValue::kNone,   LootMode::kExcursion);
                else if (op == Vocab::kActLootMuseum)         acted = LootNearby(a_follower, Category::Museum,  a_now, RE::ActorValue::kNone,    LootMode::kExcursion);
                else if (op == Vocab::kActSteal)              acted = LootNearby(a_follower, Category::Steal,   a_now, RE::ActorValue::kNone,    LootMode::kExcursion);   // batch L, G13
                else if (op == Vocab::kActPickLocks)          acted = LootNearby(a_follower, Category::PickLocks, a_now, RE::ActorValue::kNone,  LootMode::kExcursion);   // batch L, G14
                else if (op == Vocab::kActWait) return false;   // Wait is the user's deliberate STOP
                                                         // gambit (#3.3): end the batch -- returning
                                                         // false with nothing "waiting" makes Holding
                                                         // release. A hard return (not `break`) so
                                                         // pass 1 can't override the user's stop.
                else isLoot = false;
                if (isLoot && acted) return true;
                start = choice.rank + 1;   // skip non-loot / no-op, try next
            }
            }
            // IAUS LOOTING: a table with no need-loot row reaches the pass here (a Wait rule returned above).
            for (int p = 0; p < 2 && iausLoot; ++p)
                if (!iausDone[p] && runIausExcursion(p == 0)) return true;
            // TOWN PHASE 2 R8: the smithing want list's materials ride the same leg boundaries, gambit or not (Service.cpp has the
            // always-on pass for the idle tick). A Wait rule returned above.
            if (Errand::Smith::WantsMaterials(a_follower) &&
                LootNearby(a_follower, Category::SmithMats, a_now, RE::ActorValue::kNone, LootMode::kExcursion))
                return true;
            return false;
        }

    // ── THE LOADED-WORLD REFERENCE WALK (declared in Logistics.h; ENGINE_NOTES §0.30) ──────────────────────
    // Offsets, from the disassembly of the unpacked executables (2026-10-20):
    //   TES::interiorCell +0xC0: TES::GetCell reads [rcx+0xC0] first (1.6.1170 0x19E850, 1.5.97 0x155090).
    //   TES::gridCells    +0x78, GridArray::length +0x10, GridCellArray::cells +0x18, slot = cells[x*length + y]:
    //                     the grid slot accessor 1.6.1170 0x221830, called from 0x19E640 on [rbx+0x78].
    //                     1.7.104 (2026-10-20): TES::GetCell 0x1A3C60 reads [rcx+0xC0] first; 0x1A3A4C loads [rbx+0x78] for the
    //                     accessor 0x227120 (length +0x10, cells +0x18). TES::worldSpace re-counted the same day over the GetSkyCell
    //                     callers whose base is the TES singleton: 13 at +0x148 on 1.6.1170, 10 at +0x140 on 1.5.97, 13 at +0x148 on 1.7.104.
    //   TES::worldSpace   +0x140 on 1.5.97 (every caller of GetSkyCell 0x2B63B0 loads rcx from [reg+0x140]),
    //                     +0x148 on 1.6.1170 (39 callers of GetSkyCell 0x30B070), 1.7.104 (40 callers of 0x311640); 1.5.97 has 35.
    //                     CommonLib's TES.h compiles +0x140 for every build, which is the defect this walk avoids.
    //   TESWorldSpace::skyCell +0xF8: GetSkyCell's first read on all three builds (`mov rdi,[rsi+0xF8]`).
    namespace {
        static_assert(offsetof(RE::TES, interiorCell) == 0xC0, "TES::interiorCell moved: re-verify ForEachLoadedRef");
        static_assert(offsetof(RE::TES, gridCells) == 0x78, "TES::gridCells moved: re-verify ForEachLoadedRef");
        static_assert(offsetof(RE::GridArray, length) == 0x10, "GridArray::length moved: re-verify ForEachLoadedRef");
        static_assert(offsetof(RE::GridCellArray, cells) == 0x18, "GridCellArray::cells moved: re-verify ForEachLoadedRef");
        static_assert(offsetof(RE::TESWorldSpace, skyCell) == 0xF8, "TESWorldSpace::skyCell moved: re-verify ForEachLoadedRef");

        // TES::worldSpace at the offset verified for the running build; null on any other build (the sky cell is then skipped).
        RE::TESWorldSpace* LoadedWorldSpace(const RE::TES* a_tes) {
            std::size_t off = 0;
            if (Runtime::IsVerified1_5_97())                                        off = 0x140;
            else if (Runtime::IsVerified1_6_1170() || Runtime::IsVerified1_7_104()) off = 0x148;
            else return nullptr;
            return *reinterpret_cast<RE::TESWorldSpace* const*>(reinterpret_cast<const std::uint8_t*>(a_tes) + off);
        }

        // a_origin null = every reference (CommonLib's ForEachReference); otherwise the InRange form.
        void WalkLoaded(const RE::NiPoint3* a_origin, float a_radius,
                        const std::function<RE::BSContainer::ForEachResult(RE::TESObjectREFR*)>& a_fn) {
            auto* tes = RE::TES::GetSingleton();
            if (!tes) return;
            auto walkCell = [&](RE::TESObjectCELL* a_cell) {
                if (a_origin) a_cell->ForEachReferenceInRange(*a_origin, a_radius, a_fn);
                else          a_cell->ForEachReference(a_fn);
            };
            if (auto* interior = tes->interiorCell) {
                walkCell(interior);
            } else if (auto* grid = tes->gridCells; grid && grid->length > 0) {
                const std::uint32_t len = grid->length;
                for (std::uint32_t x = 0; x < len; ++x) {
                    for (std::uint32_t y = 0; y < len; ++y) {
                        auto* cell = grid->GetCell(x, y);
                        if (!cell || !cell->IsAttached()) continue;
                        if (a_origin) {   // CommonLib's prefilter: the cell's 4096-unit square overlaps the radius box
                            const auto* c = cell->GetCoordinates();
                            if (!c) continue;
                            if (!(c->worldX < a_origin->x + a_radius && c->worldX + 4096.0f > a_origin->x - a_radius &&
                                  c->worldY < a_origin->y + a_radius && c->worldY + 4096.0f > a_origin->y - a_radius))
                                continue;
                        }
                        walkCell(cell);
                    }
                }
            }
            static std::once_flag s_unknownBuildWarn;
            if (!Runtime::IsVerified1_5_97() && !Runtime::IsVerified1_6_1170() && !Runtime::IsVerified1_7_104())
                std::call_once(s_unknownBuildWarn, [] {
                    spdlog::warn("[loot] ForEachLoadedRef: unknown runtime build, the worldspace sky cell is SKIPPED (no verified TES::worldSpace offset)");
                });
            if (auto* ws = LoadedWorldSpace(tes))
                if (auto* sky = ws->skyCell) walkCell(sky);
        }
    }

    void ForEachLoadedRef(const std::function<RE::BSContainer::ForEachResult(RE::TESObjectREFR*)>& a_fn) {
        WalkLoaded(nullptr, 0.0f, a_fn);
    }

    void ForEachLoadedRefInRange(const RE::NiPoint3& a_origin, float a_radius,
                                 const std::function<RE::BSContainer::ForEachResult(RE::TESObjectREFR*)>& a_fn) {
        if (a_radius > 0.0f) WalkLoaded(&a_origin, a_radius, a_fn);
        else                 WalkLoaded(nullptr, 0.0f, a_fn);   // CommonLib's fallback for a non-positive radius
    }
}
