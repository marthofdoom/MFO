// logistics/Economy.cpp -- the #21 ECONOMY: mage-apparel scoring, vendor lists,
// the College tome-gate unlock, buy thresholds, EconomyProbe (sell + buy) and
// the public GEAR/TOME buy helpers shared with TradeBridge::PlanBuy.
// Split out of the old native/Logistics*.cpp by the wave-2 subsystem-folder split
// (2026-09-25): a pure move, proven function by function with tools/splitcheck.
// Logistics_Economy.cpp -- the #21 ECONOMY side of the logistics family
// (split mechanically out of Logistics.cpp, no logic change): mage-apparel
// scoring, the vendor probe (EconomyProbe + BuildBuyThresholds), College
// tome-gate unlock, owned-gear equip pass, and the public GEAR/TOME buy
// helpers shared with TradeBridge::PlanBuy (see Logistics.h).
#include "Logistics_internal.h"
#include "GemRules.h"
#include "Pricing.h"           // town phase 2 R2: the follower-own barter price model
#include "apmf/APMFBridge.h"   // feat/mfo-equip-authority: the ch.17 claim + SetEquipSet declaration
#include "Lotd.h"                // LOTD: never sell a relic the museum still needs
#include "Errand_internal.h"      // town errands: ErrandShop / ErrandPlanned (the plan entry below)
#include "Storage.h"              // off-class storage: HoldFromSale in the sell loop (86e3t212u)
#include <format>
#include <algorithm>     // std::any_of / std::sort in the declaration builder
#include <unordered_set> // g_playerPicks -- the player-dressed pieces per follower

namespace MFO::Logistics {

        // How strongly this armor boosts the target school: the count of
        // beneficial fortify-<school> effects on its BASE enchantment (a_outMag
        // sums their magnitudes -- the fanciness input below), with a
        // keyword-tag last resort for gear whose school lives nowhere in its
        // effects. A RUNTIME read of the candidate's own record, deliberately
        // NOT a catalog field, so it works out-of-box on modded gear with no
        // patcher run. Pure form data -> worker-safe. Player-enchanted
        // INSTANCES carry their enchant in extra data, not the base form --
        // out of scope (world/corpse mage gear is base-enchanted).
        int SchoolMatchScore(const RE::TESObjectARMO* a_armo, RE::ActorValue a_school,
                             float* a_outMag = nullptr) {
            if (a_outMag) *a_outMag = 0.0f;
            if (!a_armo || a_school == RE::ActorValue::kNone) return 0;
            int score = 0;
            const auto* ench = a_armo->formEnchanting;
            if (ench) {
                for (const auto* e : ench->effects) {
                    const auto* mgef = e ? e->baseEffect : nullptr;
                    if (!mgef) continue;
                    using Flag = RE::EffectSetting::EffectSettingData::Flag;
                    // A curse ("Destruction costs MORE") must never read as a boost.
                    if (mgef->data.flags.any(Flag::kDetrimental) ||
                        mgef->data.flags.any(Flag::kHostile)) continue;
                    if (EffectBoostSchool(mgef) != a_school) continue;
                    ++score;
                    if (a_outMag) *a_outMag += e->GetMagnitude();
                }
                // The effects said nothing but the ENCHANTMENT record itself
                // is school-tagged -- count it once (magnitude unknown, so the
                // fanciness rank falls back to gold value alone).
                if (score == 0 && SchoolFromKeywords(ench) == a_school) score = 1;
            }
            // ...and the ARMO record's own tags, for robes whose school is
            // authored only as an item keyword.
            if (score == 0 && SchoolFromKeywords(a_armo) == a_school) score = 1;
            return score;
        }

        // The slots MAGE gear lives on: body robe, head hood (head+hair bits)
        // or circlet, hands, feet. Deliberately NOT amulet/ring (jewellery is
        // the player's Valuables tier, looted separately) and NOT shield/
        // forearms/calves -- school apparel never occupies those, and scoping
        // the preference here means a magic user's OTHER slots keep the plain
        // rating rules (don't strip gear he legitimately uses).
        using BipedSlot = RE::BGSBipedObjectForm::BipedObjectSlot;
        constexpr BipedSlot kMageSlots[] = {
            BipedSlot::kHead, BipedSlot::kHair, BipedSlot::kCirclet,
            BipedSlot::kBody, BipedSlot::kHands, BipedSlot::kFeet,
        };

        // The mage-apparel ranking key. SCHOOL MATCH IS PRIMARY -- a fancy
        // wrong-school robe must never beat a plain right-school one (marth);
        // FANCINESS (base gold value + total fortify-school magnitude) ranks
        // within a school tier, so with MEO's finer enchanted stock in the
        // world the richer robe wins. Both are form-DATA reads, worker-safe.
        // (MEO socket-capacity scoring was considered and rejected: MEO_API
        // queries are main-thread-only per MEOBridge.h, and this runs on the
        // worker -- value+magnitude already ranks MEO gear up, and the
        // existing gem transfer below carries invested gems onto the upgrade.)
        struct MageKey { int score = 0; float fancy = -1.0f; };
        MageKey MageApparelKey(const RE::TESObjectARMO* a_armo, RE::ActorValue a_school) {
            float mag = 0.0f;
            const int score = SchoolMatchScore(a_armo, a_school, &mag);
            const auto value = static_cast<float>(std::max<std::int32_t>(a_armo->GetGoldValue(), 0));
            return { score, value + mag };
        }
        bool MageKeyBeats(const MageKey& a_cand, const MageKey& a_worn) {
            return a_cand.score > a_worn.score ||
                   (a_cand.score == a_worn.score && a_cand.fancy > a_worn.fancy);
        }

        // ── per-candidate apparel diagnostics (v1.0.31) ─────────────────────
        // The v1.0.29 field failure was INVISIBLE: Marcurio's valid Destruction
        // robe scored 0 (its LoreRim enchantment wired no vanilla school AV)
        // and the log only ever showed the winner, so there was nothing to
        // debug from -- just "circlet -> best" and a wrong guess. Dump the
        // REAL record data for every apparel candidate a magic user evaluates:
        // if the broadened chain STILL misses on some robe, the next fix comes
        // from this log, not another guess. Throttled by a session-scope
        // dedupe (one dump per base form + target school): corpses repeat the
        // same base records endlessly and peek passes re-walk them every tick,
        // so without the dedupe this would spam. Touched only from the
        // logistics worker (sequential, like g_svc) -> no lock needed.
        void LogMageApparelDiag(RE::TESObjectARMO* a_armo, RE::ActorValue a_school) {
            static std::unordered_set<std::uint64_t> s_seen;
            const auto key = static_cast<std::uint64_t>(a_armo->GetFormID()) |
                             (static_cast<std::uint64_t>(a_school) << 32);
            if (s_seen.size() > 512) s_seen.clear();   // bounded; worst case is a re-dump
            if (!s_seen.insert(key).second) return;

            float     mag   = 0.0f;
            const int score = SchoolMatchScore(a_armo, a_school, &mag);
            const auto* ench = a_armo->formEnchanting;
            spdlog::info("[loot] apparel {:08X} '{}' rating={:.0f} value={} ench={:08X} kw=[{}] -> school {} score={} mag={:.0f}",
                         a_armo->GetFormID(),
                         a_armo->GetFullName() ? a_armo->GetFullName() : "?",
                         a_armo->GetArmorRating(), a_armo->GetGoldValue(),
                         ench ? ench->GetFormID() : 0, KeywordCsv(a_armo),
                         SchoolName(a_school), score, mag);
            if (!ench) return;
            int i = 0;
            for (const auto* e : ench->effects) {
                const auto* mgef = e ? e->baseEffect : nullptr;
                if (!mgef) { ++i; continue; }
                using Flag = RE::EffectSetting::EffectSettingData::Flag;
                const bool det = mgef->data.flags.any(Flag::kDetrimental) ||
                                 mgef->data.flags.any(Flag::kHostile);
                spdlog::info("[loot] apparel {:08X} eff#{} mgef={:08X} '{}' primAV={} assocSkill={} secAV={} arch={} mag={:.1f} kw=[{}] -> {}",
                             a_armo->GetFormID(), i, mgef->GetFormID(),
                             mgef->GetFullName() ? mgef->GetFullName() : "?",
                             static_cast<int>(mgef->data.primaryAV),
                             static_cast<int>(mgef->data.associatedSkill),
                             static_cast<int>(mgef->data.secondaryAV),
                             static_cast<int>(mgef->data.archetype),
                             e->GetMagnitude(), KeywordCsv(mgef),
                             det ? "curse" : SchoolName(EffectBoostSchool(mgef)));
                ++i;
            }
        }

        // The school-scored apparel path -- since v1.0.31 the magic user's
        // ONLY apparel path (ArmorIsBetter never runs for him; see the loot
        // loop). Same shape as it: a strict upgrade on at least one MAGE slot
        // it covers, beaten on none. Rules (marth, v1.0.31 -- PURE CASTER):
        //   - RATED armor -- heavy OR light, school-enchanted or not -- is
        //     NEVER mage loot. v1.0.29's first line handed "score 0 but
        //     rated" back to the rating path, which is exactly how Marcurio,
        //     a detected Destruction user, looted a Dwarven Heavy Cuirass. A
        //     magic user takes clothing/robes (rating 0) ONLY. Armor he
        //     ALREADY wears is never force-stripped: it just stops being
        //     replaced by more armor, until a school robe displaces it;
        //   - a school-MATCHING piece may replace anything on a mage slot
        //     (the point of the feature: school beats raw rating there);
        //   - a GENERIC piece (score 0 -- plain clothing) must be a GENUINE
        //     upgrade: it may dress a BARE clothing slot (head/body/hands/
        //     feet) or strictly beat worn rating-0 rags on value. It never
        //     fills an empty kHair/kCirclet bit -- a plain circlet is
        //     jewellery, the player's Valuables tier, and "Copper and
        //     Moonstone Circlet -> best" (deck log, v1.0.30) was junk, not an
        //     upgrade -- and it NEVER replaces real worn armor;
        //   - a tie does NOT swap (stable -- no loot thrash).
        // (No ArmorClassSuits call anymore: everything past the rating gate
        // is clothing, which that check passes unconditionally.)
        // #21: superseded by the unified MageApparelBuyKey (loot now uses the same
        // MEO-aware value/school ranking as buy). Kept for reference/possible reuse.
        [[maybe_unused]] bool MageApparelIsBetter(RE::Actor* a_follower, RE::TESObjectARMO* a_armo,
                                 RE::ActorValue a_school, const MageKey& a_key) {
            if (a_armo->GetArmorRating() > 0.0f)
                return false;   // PURE CASTER: rated armor is never mage loot
            const auto mask = static_cast<std::uint32_t>(a_armo->GetSlotMask());
            bool overlapsAny = false;
            bool genuine     = a_key.score > 0;   // school gear justifies itself
            for (const auto slot : kMageSlots) {
                if (!(mask & static_cast<std::uint32_t>(slot))) continue;
                overlapsAny = true;
                auto* worn = InvSnap::Items(a_follower).WornArmor(slot);
                if (!worn) {
                    // Open slot -> nothing to beat. A GENERIC piece only earns
                    // its take here when it actually DRESSES him: a bare
                    // clothing slot, never a bare circlet/hair bit.
                    if (a_key.score <= 0 &&
                        (slot == BipedSlot::kHead  || slot == BipedSlot::kBody ||
                         slot == BipedSlot::kHands || slot == BipedSlot::kFeet))
                        genuine = true;
                    continue;
                }
                if (a_key.score <= 0 && worn->GetArmorRating() > 0.0f)
                    return false;      // a generic piece never strips real armor
                if (!MageKeyBeats(a_key, MageApparelKey(worn, a_school)))
                    return false;      // beaten (or tied) on a slot it would replace
                if (a_key.score <= 0) genuine = true;   // strictly beats worn rags
            }
            return overlapsAny && genuine;
        }

        bool VendorTrades(RE::BGSListForm* a_vend, bool a_notBuySell,
                          RE::BGSKeywordForm* a_kwf) {
            if (!a_kwf) return false;
            // A null/absent VEND list: an INCLUSION list (notBuySell=false) that is
            // empty matches NOTHING (false); an EXCLUSION list (notBuySell=true) that
            // is empty excludes nothing -- a UNIVERSAL trader (true). The old
            // `!a_vend -> false` wrongly made a "sells everything" merchant (notBuySell
            // with no VEND list, a real CK/modded pattern) refuse every follower sell.
            if (!a_vend) return a_notBuySell;
            bool match = false;
            for (auto* f : a_vend->forms) {
                auto* kw = f ? f->As<RE::BGSKeyword>() : nullptr;
                if (kw && a_kwf->HasKeyword(kw)) { match = true; break; }
            }
            return a_notBuySell ? !match : match;
        }

        // ── #21 College-of-Winterhold TOME-GATE UNLOCK ──────────────────────────
        // MECHANISM (measured from the load order): each College spell-tome tier is a
        // leveled list whose chance-none (LVLD=100 => yields nothing) is overridden by
        // a GLOBAL (LVLG). Default 100 => the tome is absent from the chest. Vanilla
        // quest WISkillIncrease02 (QUST 000F2593, subject=PLAYER) sets the tier global
        // to 0 when the player crosses the tier skill, and the tome appears at the next
        // NATURAL chest restock. MFO GENERALIZES that player gate to the whole party:
        // flip the SAME global to 0 once the player OR any active follower reaches the
        // tier skill, so a follower's own skill unlocks College tomes for the party to
        // buy (EconomyProbe -> PlanBuy). Deliberately conservative:
        //   * ONE-WAY -- only ever set 0 (mirrors vanilla; never back to 100, so it
        //     never fights the player's own WISkillIncrease progression tracking);
        //   * NATURAL restock only -- NO forced chest regen, NO merchant mutation;
        //   * idempotent -- once a gate is 0 it is a no-op.
        // The 15 PC{School}{tier} globals are Skyrim.esm (load index 00) stable
        // FormIDs, enumerated with tools/esp_inspect.py (EDID -> FormID below).
        // Thresholds are the vanilla skill-tier boundaries Adept 50 / Expert 75 /
        // Master 100 (WISkillIncrease02 sets Adept@50 and Expert@75 -- confirmed;
        // Master@100 is the tier boundary. In vanilla few/no PURCHASABLE lists read the
        // Master global -- Master tomes are ritual-quest rewards -- but flipping it is
        // harmless: one-way and a no-op if nothing reads it). Any global that fails to
        // resolve (a modlist without it) is skipped safely.
        void UnlockCollegeTomes() {
            // GLOBAL rate-limit (~30s), NOT per follower-tick: a party-wide roster
            // sweep is cheap but pointless to run every 133ms.
            static Clock::time_point s_next{};
            const auto now = Clock::now();
            if (s_next.time_since_epoch().count() != 0 && now < s_next) return;
            s_next = now + std::chrono::seconds(30);

            using AV = RE::ActorValue;
            static constexpr AV kSchoolAV[5] = {
                AV::kAlteration, AV::kConjuration, AV::kDestruction, AV::kIllusion, AV::kRestoration,
            };
            // Party-wide MAX BASE skill per school. BASE (GetBaseActorValue), never
            // GetActorValue, so a temporary Fortify-<school> buff cannot exploit the
            // unlock. Player + every active follower (worker/serial domain -- the same
            // unlocked g_active read Scheduler uses; never off the worker, #4).
            float mx[5] = { 0.f, 0.f, 0.f, 0.f, 0.f };
            auto accumulate = [&](RE::Actor* a) {
                auto* o = a ? a->AsActorValueOwner() : nullptr;
                if (!o) return;
                for (int i = 0; i < 5; ++i) mx[i] = std::max(mx[i], o->GetBaseActorValue(kSchoolAV[i]));
            };
            accumulate(RE::PlayerCharacter::GetSingleton());
            for (auto& h : Followers::g_active) {
                auto ptr = h.get();
                accumulate(ptr.get());
            }

            // The gate table (esp_inspect.py, Skyrim.esm). schoolIdx indexes mx[].
            struct Gate { RE::FormID id; int schoolIdx; float threshold; const char* edid; };
            static constexpr Gate kGates[] = {
                { 0x000F2584, 0,  50.f, "PCAlterationAdept"   }, { 0x000F2585, 0,  75.f, "PCAlterationExpert"  }, { 0x000F2586, 0, 100.f, "PCAlterationMaster"  },
                { 0x000F2587, 1,  50.f, "PCConjurationAdept"  }, { 0x000F2588, 1,  75.f, "PCConjurationExpert" }, { 0x000F2589, 1, 100.f, "PCConjurationMaster" },
                { 0x000F258A, 2,  50.f, "PCDestructionAdept"  }, { 0x000F258B, 2,  75.f, "PCDestructionExpert" }, { 0x000F258C, 2, 100.f, "PCDestructionMaster" },
                { 0x000F258D, 3,  50.f, "PCIllusionAdept"     }, { 0x000F258E, 3,  75.f, "PCIllusionExpert"    }, { 0x000F258F, 3, 100.f, "PCIllusionMaster"    },
                { 0x000F2590, 4,  50.f, "PCRestorationAdept"  }, { 0x000F2591, 4,  75.f, "PCRestorationExpert" }, { 0x000F2592, 4, 100.f, "PCRestorationMaster" },
            };

            std::vector<RE::FormID> flips;
            for (const auto& g : kGates) {
                auto* glob = RE::TESForm::LookupByID<RE::TESGlobal>(g.id);
                if (!glob) continue;                       // modlist without it -> safe no-op
                if (glob->value != 0.0f && mx[g.schoolIdx] >= g.threshold) {   // one-way: only unlock
                    flips.push_back(g.id);
                    spdlog::info("[college] unlock {} -- party {} base skill {:.0f} >= {:.0f}",
                                 g.edid, SchoolName(kSchoolAV[g.schoolIdx]), mx[g.schoolIdx], g.threshold);
                }
            }
            if (flips.empty()) return;

            // Game-state mutation goes to MAIN (MFO rule). Capture FormIDs + the
            // target value only; re-resolve on-frame; re-check so it stays ONE-WAY.
            auto doFlip = [flips = std::move(flips)]() {
                for (const RE::FormID id : flips)
                    if (auto* glob = RE::TESForm::LookupByID<RE::TESGlobal>(id); glob && glob->value != 0.0f)
                        glob->value = 0.0f;
            };
            if (MainThread::IsInstalled()) MainThread::Post(doFlip);
            else                           doFlip();   // VR: pump is a no-op, keep the direct path
        }

        // ── #21 buy thresholds (Features A + B) ─────────────────────────────────
        // Computed ONCE per follower per scan on the WORKER, reusing the loot judge
        // (ComputeWeaponRoles / owned-inventory baseline / MageClothingSlot), then
        // handed to the VM-side PlanBuy as pure numbers. Keeps every follower actor-
        // value / gambit read off the VM thread (task: prefer precompute on worker).
        TradeBridge::BuyThresholds BuildBuyThresholds(RE::Actor* a_follower,
                                                      const FollowerState& a_state) {
            TradeBridge::BuyThresholds buy;
            const bool dolls = Config::g_dollsMode.load();
            // `caster` = the gambit signal, for the weapon/shield role only; APPAREL follows
            // UsesMageClothing (class by skill) and bMageWearRobes (marth).
            const bool caster         = IsCasterFollower(a_state);
            const bool useMageApparel = UsesMageClothing(a_state, a_follower) && Config::g_mageWearRobes.load();
            const std::uint8_t top2   = TopTwoSchoolMask(a_follower);

            // ── Feature A: weapon/armor/apparel thresholds (reuse the loot judge) ──
            if (Config::g_economyBuyGear.load()) {
                buy.buyGear = true;
                const bool wantsRanged = TableHasAction(a_state.combat(), Vocab::kActEquipRanged);
                const bool wantsMelee  = TableHasAction(a_state.combat(), Vocab::kActEquipMelee);
                const WeaponRoles roles = ComputeWeaponRoles(a_follower, a_state);
                const std::uint8_t baseClass = EffectiveClassPick(a_follower->GetFormID(), a_state);
                const bool baseCaster     = baseClass == 3;
                const bool baseWeaponUser = baseClass == 1 || baseClass == 2;
                // meleeTargetClass / doRanged mirror the loot judge (weapon role uses
                // 'caster' == mageMode, NOT the apparel toggle).
                const WepClass meleeTargetClass =
                    (caster && !baseWeaponUser && (baseCaster || !wantsMelee))   // base MAGE: dagger sidearm contract (marth: "Daggers only still applies")
                        ? WepClass::Other : roles.melee;
                const bool doRanged     = (caster && !wantsRanged) ? false : roles.doRanged;
                const bool wantCrossbow = roles.wantCrossbow;
                using WT = RE::WEAPON_TYPE;

                float baseScore = 0.0f;   // WeaponScore baseline (perk-style biased damage)
                // SECOND ONE-HANDER (dual wield by perks, 2026-09-14): the second-
                // best owned in-class score is the bar a second one-hander buy
                // must beat (a stack of >= 2 counts twice). Mirrors
                // BuildEquipmentContext::offHandBaseScore exactly.
                float secondScore = 0.0f;
                const bool wantOffHand = roles.offHand == 2 && meleeTargetClass == WepClass::OneHand;
                std::uint16_t myRangedDmg = 0;
                float slotRat[5]   = { 0.f, 0.f, 0.f, 0.f, 0.f };   // per ArmorBuySlot (0 head..4 shield): raw rating (diagnostic)
                float slotScore[5] = { 0.f, 0.f, 0.f, 0.f, 0.f };   // per ArmorBuySlot: ArmorScore -- THE buy baseline
                const ArmorPref armorPref = ArmorPrefFor(a_follower);   // the loot judge's own class/perk bias
                for (auto& [obj, data] : InvSnap::Items(a_follower)) {
                    if (!obj || data.first <= 0) continue;
                    if (auto* w = obj->As<RE::TESObjectWEAP>()) {
                        if (IsCreatureWeapon(w) || Catalog::IsExcluded(obj->GetFormID())) continue;
                        if (meleeTargetClass != WepClass::Other &&
                            WeaponClassOf(w->GetWeaponType()) == meleeTargetClass) {
                            const float sc = WeaponScore(roles, w);
                            if (sc > baseScore) {
                                secondScore = std::max(secondScore, baseScore);   // the old best drops to second
                                baseScore   = sc;
                                if (data.first >= 2) secondScore = std::max(secondScore, sc);
                            } else {
                                secondScore = std::max(secondScore, sc);
                            }
                        }
                        if (doRanged && RangedInFamily(w, wantCrossbow))
                            myRangedDmg = std::max(myRangedDmg, w->GetAttackDamage());
                    } else if (auto* ar = obj->As<RE::TESObjectARMO>()) {
                        if (IsCreatureArmor(ar)) continue;
                        // PER-SLOT owned baseline so a bare head/hands/feet still buys
                        // even when a good chestpiece owns a high overall rating.
                        // SCORED (2026-09-14): the baseline PlanBuy must beat is the
                        // best owned ArmorScore, so a light-skilled follower with a
                        // bare head (baseline 0) no longer buys the heavy 18 helmet
                        // (18 x 1.0) over the light 13 (13 x 2.0 = 26) -- Cicero's
                        // Falkreath Helmet, field 2026-09-14.
                        if (const int as = ArmorBuySlot(ar); as >= 0) {
                            slotRat[as]   = std::max(slotRat[as], ar->GetArmorRating());
                            slotScore[as] = std::max(slotScore[as], ArmorScore(armorPref, ar));
                        }
                    }
                }
                buy.meleeClass    = static_cast<std::int32_t>(meleeTargetClass);
                buy.meleeBaseScore = baseScore;
                buy.preferKinds    = static_cast<std::int32_t>(roles.preferKinds);
                buy.perkKind       = roles.perkKind;   // 1dfcuabd2pk: the buy planner scores a candidate with the same perk factors
                buy.wantOffHand      = wantOffHand;
                buy.offHandBaseScore = wantOffHand ? secondScore : 0.0f;
                // THE SILVER SLOT (ClickUp 86e3p2gp9): an enabled act.equip_silver rule and no silver
                // melee weapon owned -> PlanBuy buys the best affordable one (gear buy only).
                buy.wantSilver       = WantsSilverWeapon(a_follower, a_state);
                buy.silverOneHand    = buy.wantSilver && SilverNeedsOneHand(a_follower, a_state);   // review F2
                // ... a RANGED follower's silver slot is ammo of his kind (marth 2026-10-12): PlanBuy buys
                // up to kSilverAmmoStock rounds when he owns none (same gear-buy gate).
                buy.wantSilverAmmo   = WantsSilverAmmo(a_follower, a_state, buy.silverAmmoBolt);
                buy.doRanged      = doRanged;
                buy.wantCrossbow  = wantCrossbow;
                buy.rangedBaseDmg = myRangedDmg;
                // AMMO SWAP-UP (86e3ebfu3, logistics/SwapUp.cpp; marth: "an archer
                // should be willing to sell iron for better arrows"): a ranged
                // follower buys ammo of HIS kind strictly better than the weakest
                // tier he relies on, up to what carries his whole keep target on its
                // own (AmmoUpgradeBar). That purchase is what makes the old stacks
                // obsolete, and the sell list offers them on the next visit.
                if (doRanged) {
                    const int target = AmmoKeepTarget(&a_state, wantCrossbow, /*a_usesKind*/ true);
                    AmmoRank bar; std::int32_t qty = 0;
                    if (AmmoUpgradeBar(a_follower, wantCrossbow, target, bar, qty)) {
                        buy.ammoUpgrade    = true;
                        buy.ammoWantBolt   = wantCrossbow;
                        buy.ammoBarDmg     = bar.dmg;
                        buy.ammoBarValue   = bar.value;
                        buy.ammoUpgradeQty = qty;
                    }
                }
                buy.buyArmor       = !useMageApparel && !dolls;   // non-caster OR caster-in-armor: rated armor
                // A shield is in-role ONLY for a dedicated one-hand melee follower (not a
                // ranged/caster, even one carrying a 1h backup, and not a DUAL WIELDER --
                // his perks put a weapon in the left hand, roles.offHand == 2). For
                // everyone else, saturate the shield slot's baseline so PlanBuy never
                // buys one (matches the sell/keep side's usesShield and the loot path's
                // shieldUseless).
                const bool usesShield = (roles.melee == WepClass::OneHand) && !doRanged && !caster &&
                                        roles.offHand != 2;
                if (!usesShield) { slotRat[4] = 1.0e9f; slotScore[4] = 1.0e9f; }
                for (int s = 0; s < 5; ++s) {
                    buy.armorBaseRat[s]   = static_cast<std::int32_t>(slotRat[s]);
                    buy.armorBaseScore[s] = slotScore[s];
                }
                buy.armorHeavyBias = armorPref.heavyBias;
                buy.armorLightBias = armorPref.lightBias;
                buy.buyMageApparel = useMageApparel && !dolls;
                buy.noHelmets      = !WearsHelmets(&a_state);   // 86e3phy41: no head piece is bought (errands too)
                // Ranking (marth 2026-10-01): value-driven by default, with or without
                // MEO (most expensive piece per slot). Only the strict toggle ranks
                // school-enchant first.
                buy.mageSchoolPrimary = Config::g_mageApparelStrictSchool.load();
                buy.isNecromancer  = IsNecromancerFollower(a_state);
                buy.eligibleSchools= top2;

                // Per-slot owned baseline (best owned (tier,metric) per dress-up slot,
                // same ranking as the buy). Best-OWNED (not just worn) so a bought
                // piece raises the bar and is not re-bought next visit; keepArmor
                // protects it from re-sell.
                if (buy.buyMageApparel) {
                    for (auto& [obj, data] : InvSnap::Items(a_follower)) {
                        if (!obj || data.first <= 0) continue;
                        auto* ar = obj->As<RE::TESObjectARMO>();
                        if (!ar || ar->GetArmorRating() > 0.0f) continue;
                        const int slot = MageClothingSlot(ar);
                        if (slot < 0) continue;
                        int tier = 0; std::int32_t metric = 0;
                        // allowVillain=true: an owned piece counts as baseline regardless.
                        if (!MageApparelBuyKey(ar, top2, buy.mageSchoolPrimary, true, tier, metric)) continue;
                        if (tier > buy.mageBaseTier[slot] ||
                            (tier == buy.mageBaseTier[slot] && metric > buy.mageBaseMetric[slot])) {
                            buy.mageBaseTier[slot]   = tier;
                            buy.mageBaseMetric[slot] = metric;
                        }
                    }
                }

                // EQUIP OFF IN HARBINGER (ABI v29, ClickUp 1dfcuabbh1e; the sell scan's block in EconomyProbeImpl):
                // with MFO's EquipWeapon / EquipArmor priority at 0 he never buys an upgrade of that kind, which the
                // sell scan would only sell again next visit. Ammo (the swap-up, silver ammo) is untouched. A shield
                // follows EquipWeapon (it holds the left hand). APMFBridge logs once per change.
                const bool buyWeaponOn = APMFBridge::EquipWeaponEnabled();
                const bool buyArmorOn  = APMFBridge::EquipArmorEnabled();
                if (!buyWeaponOn) {
                    buy.meleeClass       = static_cast<std::int32_t>(WepClass::Other);   // 3 = no melee buy
                    buy.wantOffHand      = false;
                    buy.offHandBaseScore = 0.0f;
                    buy.wantSilver       = false;
                    buy.silverOneHand    = false;
                    buy.doRanged         = false;   // PlanBuy's ranged weapon category only
                    buy.armorBaseRat[4]   = static_cast<std::int32_t>(1.0e9f);   // no shield (the !usesShield saturation)
                    buy.armorBaseScore[4] = 1.0e9f;
                }
                if (!buyArmorOn) {
                    buy.buyArmor       = false;
                    buy.buyMageApparel = false;
                }
                // When a facet is off and nothing gear-shaped is left (no weapon, armor, apparel or silver ammo buy):
                // no gear wish either, so an errand plans no gear stop for him. buyMageApparel and silver ammo ride
                // buyGear in PlanBuy. With both facets on this changes nothing.
                const bool anyWeaponBuy = buy.meleeClass != static_cast<std::int32_t>(WepClass::Other) ||
                                          buy.doRanged || buy.wantSilver || buy.wantOffHand;
                if ((!buyWeaponOn || !buyArmorOn) && !anyWeaponBuy && !buy.buyArmor && !buy.buyMageApparel &&
                    !buy.wantSilverAmmo)
                    buy.buyGear = false;
            }

            // ── Feature B: tome buy (caster w/ a cast gambit; independent of
            //    bMageWearRobes and g_magicLoadout -- gated on HasCastGambit). ──
            if (Config::g_economyBuyTomes.load() && HasCastGambit(a_state)) {
                buy.buyTomes = true;
                buy.eligibleSchools = top2;
            }
            return buy;
        }

        // The probe proper. a_shops / a_planOut are the TOWN ERRAND PLAN extension (EconomyErrandPlan below): extra
        // candidates that are FACTIONS whose vendor actor may not be loaded (an interior shop), and the per-candidate
        // ORDER the plan hands back (the simulation replays it later; MFO never reads an unloaded follower's inventory).
        // Both null = the legacy / R1a path, unchanged.
        static void EconomyProbeImpl(RE::Actor* a_follower, const FollowerState& a_state,
                          Clock::time_point a_now, ErrandProbe* a_errand,
                          const std::vector<ErrandShop>* a_shops, std::vector<ErrandPlanned>* a_planOut,
                          const ErrandPlanned* a_share = nullptr, int a_purseCap = -1) {
            const auto& a_logistics = a_state.logistics();
            const auto fid = a_follower->GetFormID();
            if (!InvSnap::Ready(a_follower)) return;   // INVARIANTS #84: nothing here is decided, confirmed or pruned on an unread pack (never inside a tick for a party member: the tick gate)

            // Per-follower SCAN cooldown -- the cell walk itself is the
            // cost being limited here, same pattern as the other diagnostics.
            // TOWN ERRAND mode (a_errand, logistics/Errand.cpp): the errand owns the cadence and the
            // candidate list, so no scan clock and no cell walk -- everything below the walk is shared.
            auto& sn = g_econScan[fid];
            if (!a_errand) {
                if (sn.time_since_epoch().count() != 0 && a_now < sn) return;
                sn = a_now + std::chrono::seconds(2);   // vendor-scan cadence (was 15s, then 6 -- snappier shopping)
            }

            // Same crash4-safe walk as LootNearby: the follower's OWN attached
            // cell, never TES::ForEachReferenceInRange (§0.30).
            auto* cell = a_follower->GetParentCell();
            if (!a_errand && (!cell || !cell->IsAttached())) return;
            const auto  origin      = a_follower->GetPosition();
            const float kLootRadius = Config::g_lootRadius.load();

            // COLLECT-THEN-ACT (#2): handles only inside the walk; the inventory
            // reads happen after it. LIVING actors only -- corpses are loot,
            // not merchants.
            constexpr size_t kMaxVendorCands = 16;
            auto* pc = RE::PlayerCharacter::GetSingleton();
            std::vector<RE::ActorHandle> living;
            living.reserve(kMaxVendorCands);
            if (!a_errand)   // errand mode: the candidates come from the errand's catalog (below)
            cell->ForEachReferenceInRange(origin, kLootRadius,
                [&](RE::TESObjectREFR* a_ref) {
                    if (living.size() >= kMaxVendorCands) return RE::BSContainer::ForEachResult::kStop;
                    auto* actor = a_ref->As<RE::Actor>();
                    if (!actor || actor == a_follower || actor == pc || actor->IsDead() ||
                        actor->IsDisabled() || actor->IsMarkedForDeletion())
                        return RE::BSContainer::ForEachResult::kContinue;
                    // A fellow FOLLOWER is never a merchant. Auri carries a stray
                    // vendor faction (IsVendor && OffersServices both pass), but her
                    // "merchant container" is malformed -- reading it null-derefs a
                    // form cast and CTDs (crash 2026-07-31, thread on the job worker).
                    // Teammates trade through the player, not each other.
                    if (actor->IsPlayerTeammate())
                        return RE::BSContainer::ForEachResult::kContinue;
                    living.push_back(actor->GetHandle());
                    return RE::BSContainer::ForEachResult::kContinue;
                });
            if (a_errand) living = a_errand->vendors;

            // PHASE 4 anti-thrash + don't-trade-mid-loot.
            // (a) A follower already walking to loot must not break off to trade --
            //     loot and trade never overlap; finish the excursion first.
            if (SlotOf(fid)) return;
            // (b) Per-follower TRADE cooldown: at most one trade dispatch per window,
            //     so a purchase SETTLES (the arrow/potion count updates) before the
            //     next scan re-evaluates the need. Without it a follower near two
            //     vendors traded with BOTH in the same scan and over-bought (field:
            //     Erik +17 @ Ysolda AND +22 @ Adrianne, same second).
            if (auto& tn = g_econTrade[fid]; !a_errand && tn.time_since_epoch().count() != 0 && a_now < tn) return;

            // #21 buy thresholds (weapon/armor/apparel/tome) -- built ONCE on the
            // worker from the follower's own inventory/skills/gambits, reused for
            // every candidate vendor this scan and passed opaque to PlanBuy.
            TradeBridge::BuyThresholds buy = BuildBuyThresholds(a_follower, a_state);   // R5: a trip stop's share narrows its wishes (below)
            // TOWN PHASE 2 R8 (errand mode only): the smithing materials his planned tempers still need, whatever his gambits
            // (marth: "regardless of gambits a follower will loot or buy whats needed for town errand smithing"). A cache read.
            if (a_errand) Errand::Smith::FillMaterials(fid, buy.smithMats);

            // Build A: warm the follower's carried-gem cache on the MAIN thread for
            // the NEXT scan (GetActorGemsCarried is main-thread only; the sell loop
            // below READS the cache, one-scan-stale). No-op when MEO < ABI v2.
            MEOBridge::RequestCarriedGemRefresh(a_follower);

            // #21 SELL-side per-follower params (same for every candidate vendor):
            //  (a) MERCHANT-PERK BYPASS -- a follower holding the "sell anything" perk
            //      (vanilla Merchant / Ordinator Salesman) sells outside the vendor's
            //      buy filter, like the player. Followers hold perks on the base TESNPC,
            //      so HasPerk under-reports -- dual-check GetActorBase()->GetPerkIndex
            //      too (the OwnsExactPerk idiom, ProgAllocator.cpp:506).
            bool sellAnything = false;
            if (Config::g_merchantPerkBypass.load()) {
                if (auto* perk = RE::TESForm::LookupByID<RE::BGSPerk>(Config::g_merchantPerkID.load())) {
                    auto* base = a_follower->GetActorBase();
                    sellAnything = (base && base->GetPerkIndex(perk).has_value()) ||
                                   a_follower->HasPerk(perk);
                }
            }
            //  (b) SELL PRICE (town phase 2 R2): the follower's OWN barter multiplier -- Speech from the real GMSTs
            //      plus his kModSellPrices perks -- is resolved PER VENDOR in the loop below (logistics/Pricing.h).
            //      Candidates carry the BASE value; the row's unit price is Apply(base, quote.sell) there.

            // ---- FOLLOWER-SIDE STATE (vendor-independent) -----------------------
            // Everything from here through the sell-candidate build + buy-needs
            // scan draws only on a_follower's own inventory/skills/gambits and
            // global Config -- NEVER on the per-vendor `h`/`vendor`/`fac`/`chest`.
            // It used to sit inside the `for (auto& h : living)` loop below and
            // get fully recomputed for up to kMaxVendorCands=16 vendor candidates
            // every scan (SEV3 perf). Computed ONCE here instead; only the current
            // vendor's own buy/sell keyword filter (VendorTrades) and the chest/
            // gold read legitimately vary per vendor, so those alone remain in
            // the loop.

            // KEEP THE LOADOUT -- THE SWAP-UP RULE's keep half (86e3ebfu3). The
            // keep set (best weapon per class bucket, worn + best-scored armor per
            // logical slot) moved VERBATIM to logistics/SwapUp.cpp ComputeKeepSet so
            // the loot side reads the
            // SAME set this sell list does (its superseded-gear drop was removed 2026-10-18). Everything outside it is superseded and
            // sells below; the full rationale is there.
            const KeepSet keep = ComputeKeepSet(a_follower, a_state);
            const WeaponRoles& keepRoles   = keep.roles;
            const auto&        keepWeapons = keep.weapons;
            const auto&        keepArmor   = keep.armor;
            const auto&        bestBySlot  = keep.bestBySlot;

            // EQUIP OFF IN HARBINGER (ABI v29, ClickUp 1dfcuabbh1e). marth 2026-10-25: "Weapon, or outfit
            // equipping being disabled(0) in harbinger, also informs MFO so that better equipment that is looted
            // is still green for selling." With MFO's EquipWeapon / EquipArmor priority at 0 none of its equip
            // claims win on that facet, so an unworn upgrade the keep set would hold for him is never put on: it
            // SELLS instead. Read once per scan (APMFBridge, one log line per change). A worn item is untouched
            // (the `worn` gate below still keeps it). WEAPONS stay narrower: only an unworn weapon of the SAME
            // class as one he is holding is an upgrade; his other-class weapon (an archer's sheathed sword, a
            // fighter's spare bow) is his loadout, which the engine still switches between, and stays kept. A
            // shield ranks on EquipWeapon (Harbinger's FacetForEquipCats: it holds the left hand).
            // The per-follower inputs of the keep gates below (EquipWeapon / EquipArmor, held weapons, the MFO-B24 mage mode) live in
            // SaleKeepGates (end of this file) so logistics/Storage.cpp judges a stored piece by the SAME gates (86e3t212u review F2).
            const SaleKeepGates gates = BuildSaleKeepGates(a_follower, a_state);

            int purse = 0;
            // GEM HANDLING (marth: NEVER HOARD -- ungem-then-sell where possible,
            // sell-as-is otherwise; only the shipped/OFF behavior protects). A
            // gemmed junk item must still SELL. GetActorGemsCarried (MEO v2) scans
            // the WHOLE inventory for real socketed gems; the (base,uid)->slots set
            // is cached per follower (main-thread refresh above), read here.
            //   * MEO v3 (unsocket): a WARM-cache gemmed item -> queue UnsocketGem
            //     for each slot (UnsocketItemGems, de-duped) and DON'T sell it this
            //     scan; it sells once the async unsocket lands + the cache refreshes
            //     (it drops out of the gemmed set). Gems accumulate as loose gems.
            //     Unconditional -- already never hoards, toggle doesn't change it.
            //   * MEO v2 only (detect, no unsocket -- can't extract): bLootSpecialItems
            //     ON (default) -- SELL it AS-IS, gems included (never hoard; v2 has
            //     no extraction path so this is the only way it ever sells). OFF --
            //     PROTECT (shipped behavior): hold the gemmed item, don't sell.
            //   * COLD cache (not yet warmed, v2/v3): conservative -- don't sell
            //     ANY nonzero-uid instance this scan (can't know slots yet); brief,
            //     never permanent, unaffected by the toggle. Once warm: v3 extracts,
            //     v2 sells-as-is (ON) or protects (OFF).
            //   * MEO < v2 / absent: NO gem handling (worn + keepWeapons/keepArmor
            //     still protect worn gems); the bare-uid over-block never returns.
            // MULTI-INSTANCE: GetInventory aggregates a base's instances into one
            // entry with multiple extraLists -- check EVERY uid.
            const bool gemSupported = MEOBridge::CarriedGemsSupported();
            const bool gemWarmed    = gemSupported && MEOBridge::CacheWarmed(fid);
            const bool gemUnsocket  = MEOBridge::CarriedGemUnsocketSupported();   // v3
            const bool sellSocketed = Config::g_lootSpecialItems.load();   // v2-only: sell as-is instead of hoarding
            // Returns true = DON'T sell this scan; side-effect (v3 warm) = queue
            // the ungem so it can sell later.
            auto gemHold = [&](const InvSnap::Entry* e, RE::FormID base) -> bool {
                if (!gemSupported || !e) return false;
                bool hold = false;
                for (const auto& cp : e->copies) {
                    if (!cp.hasUid || cp.uid == 0) continue;
                    if (!gemWarmed) { hold = true; continue; }   // cold: protect, can't extract yet
                    if (MEOBridge::IsCarriedGemmed(fid, base, cp.uid)) {
                        if (gemUnsocket) {   // v3: extract this instance's gems -> sells ungemmed later
                            hold = true;
                            MEOBridge::UnsocketItemGems(a_follower, base, cp.uid);
                        } else if (!sellSocketed) {
                            hold = true;   // v2-only, toggle OFF: protect (shipped behavior)
                        }
                        // v2-only, toggle ON: no extraction path -- fall through and
                        // sell it as-is (gems included) rather than hoard it forever.
                    }
                }
                return hold;
            };

            // [sell] per-item EXCLUSION diagnostic. Rate-limited ~15s/follower via a
            // worker-sequential static (one ServiceFollower at a time -- same pattern
            // as s_nextMageFix/s_nextHeal, no lock). Names WHY each weap/armo is not
            // offered, so a "sell n=0" is never a black box again. INFO-level, cheap.
            static std::unordered_map<RE::FormID, Clock::time_point> s_nextSellDiag;
            bool diag = false;
            {
                const auto now = Clock::now();
                auto& nx = s_nextSellDiag[fid];
                if (now >= nx) { diag = true; nx = now + std::chrono::seconds(15); }
            }
            auto sdiag = [&](RE::TESBoundObject* o, const char* why) {
                if (diag) spdlog::info("[sell] {:08X} '{}' -> {}", fid,
                                       o && o->GetName() ? o->GetName() : "?", why);
            };
            if (diag)
                spdlog::info("[sell] {:08X} scanning (sellAnything={})", fid, sellAnything);

            const bool umaSell = UsesMageClothing(a_state, a_follower) && Config::g_mageWearRobes.load() &&
                                 !Config::g_dollsMode.load();

            // SELL CANDIDATES: the follower's OWN unworn weapons/armour (jewellery is
            // ARMO, so IsJewelryPiece rides along) + valuable MISC that clear every
            // follower-side guard (quest/stock/keep/gem/catalog). Everything EXCEPT
            // the vendor's own buy/sell keyword filter (VendorTrades) -- the one gate
            // that legitimately differs per candidate vendor -- is decided here; that
            // filter is applied per-vendor below against this shared candidate list.
            struct SellCandidate {
                RE::TESBoundObject* obj;
                std::int32_t        count;
                std::int32_t        price;     // sort key only: the base value (the row price is per vendor, below)
                bool                jewelry;
                RE::BGSKeywordForm* kwf;
                const char*         passTag;   // sdiag label once the vendor filter clears it
                bool                minOne = false;   // ammo rows never price below 1g (as before R2)
                ErrandShops::Stolen stolen = ErrandShops::Stolen::None;   // R6: filled below, once, from his copies' ExtraOwnership
            };
            std::vector<SellCandidate> sellCandidates;
            std::vector<GemRules::HoldKey> saleTouched;   // items the sale path checked this scan (GemRules holds)
            for (auto& [obj, data] : InvSnap::Items(a_follower)) {
                if (!obj || data.first <= 0) continue;
                if (obj->GetFormID() == 0x0000000F) { purse += static_cast<int>(data.first); continue; }
                // LOTD (feat/mfo-lotd, marth 2026-09-24: "museum items cannot be sold if
                // needed"): a relic THIS follower is covering for the museum never sells.
                if (Lotd::HoldFromSale(fid, obj)) { sdiag(obj, "museum"); continue; }
                // TOWN PHASE 2 R8: a material his smithing want list uses (ingots, leather, strips ...) is never sold -- IsValuableMisc
                // would otherwise offer the very ingots the smith stop needs.
                if (Errand::Smith::HoldFromSale(fid, obj->GetFormID())) { sdiag(obj, "smithing material"); continue; }
                auto* weap = obj->As<RE::TESObjectWEAP>();
                auto* armo = obj->As<RE::TESObjectARMO>();
                if (!weap && !armo) {
                    // MISC closer for the "Loot valuables (to sell)" gambit -- a
                    // value-dense MISC item (IsValuableMisc, shared def in
                    // Logistics_Loot.cpp) gets the SAME guard order as equipment
                    // above: per-instance quest protection, catalog exclusion
                    // (unconditional here, matching the equipment sell path's
                    // Catalog::IsExcluded below -- NOT gated by bLootSpecialItems),
                    // then (deferred, per-vendor) the vendor's buy/sell keyword
                    // filter. Non-valuable MISC (keys, notes, clutter) is untouched.
                    if (IsValuableMisc(obj)) {
                        auto* mentry = data.second.get();
                        if (IsQuestObjectInstance(mentry))         { sdiag(obj, "quest"); continue; }
                        if (Catalog::IsExcluded(obj->GetFormID())) { sdiag(obj, "excluded"); continue; }
                        auto* misc = obj->As<RE::TESObjectMISC>();
                        auto* mkwf = static_cast<RE::BGSKeywordForm*>(misc);
                        const std::int32_t baseVal = mentry ? mentry->GetValue() : 0;
                        sellCandidates.push_back(SellCandidate{
                            obj, static_cast<std::int32_t>(data.first),
                            baseVal,
                            false, mkwf, "valuable" });
                    }
                    continue;
                }
                if (IsStockGear(fid, obj->GetFormID())) { sdiag(obj, "stock"); continue; }        // T#69 own signature gear
                // CONVERGENCE (marth): a WORN piece that is NOT its slot's best (a strictly
                // kept-better exists) is a redundant inferior. The engine keeps re-applying
                // it from the follower's DEFAULT OUTFIT, so unequip-and-wait never wins the
                // race. Instead flag it and SELL it even while worn -- it bypasses the
                // keepArmor/IsWorn gates below, the gem (if any) is extracted first, and the
                // trade's RemoveItem unequips it on sale. Once it's gone the engine has
                // nothing to put back (Jesper's Nord Tribal outfit, Auri's spare boots).
                // "Best" for rated armor is bestBySlot's ArmorScore ranking (above), so a
                // worn HEAVY cuirass on a light-skilled follower who owns a light one is
                // exactly this case: the off-class piece is what gets force-sold.
                bool redundantInferior = false;
                if (armo && data.second && data.second->IsWorn() && !bestBySlot.empty()) {
                    int sk = -1;
                    if (umaSell)                            { sk = MageClothingSlot(armo); }   // mage: robes + rated armor share one body bucket
                    else if (armo->GetArmorRating() > 0.0f) { const int ls = ArmorBuySlot(armo); if (ls >= 0) sk = 10 + ls; }
                    if (sk >= 0) {
                        auto bit = bestBySlot.find(sk);
                        if (bit != bestBySlot.end() && bit->second && bit->second != obj)
                            redundantInferior = true;
                    }
                }
                // 86e3phy41 "Wear helmets" OFF: a helmet he carries stays in the bag (the keep set holds every
                // one), so a WORN helmet is not a redundant inferior either -- it is withheld from the
                // declaration, not sold. Blacklisted apparel still force-sells below.
                if (redundantInferior && IsHelmetPiece(armo) && !WearsHelmets(&a_state)) redundantInferior = false;
                // THE WEAR JUDGE HAS THE LAST WORD ON A WORN PIECE (Cicero's helmet loop):
                // bestBySlot is the KEEP set's ranking, a different judge from the armor
                // choice's slate (per-biped-bit ArmorIsBetter + worn incumbency, or the mage
                // set). When they disagree the worn piece is kept by the choice yet force-sold
                // here, then gemHold extracted its gem, MEO re-socketed it and re-equipped it,
                // every scan. A worn piece the declared set keeps is not being sold: no
                // force-sell, no gemHold, no unequip. (Blacklisted apparel still force-sells.)
                if (redundantInferior && !IsBlacklistedApparel(armo) &&
                    DeclaredSetKeeps(a_follower, a_state, armo)) {
                    redundantInferior = false;
                    sdiag(obj, "worn, kept by the armor choice -> not selling (no unequip, no gem hold)");
                    continue;
                }
                // ── A WORN ITEM IN A CATEGORY OUR OWN DECLARATION DENIES ──────────
                // (fix/mfo-spell-authority-0922; Cicero's shield, field 2026-09-22.)
                // The gate order below tests `worn` BEFORE everything after it and
                // reads worn as "keep". For a category MFO's OWN equip declaration
                // DENIES that is wrong in one direction only, and permanently: the
                // seat refuses every re-equip of the category (so the item can never
                // legitimately come back), APMF ch.17 never UNEQUIPS an already-worn
                // one, and nothing in MFO takes it off either -- so it stays "worn"
                // for the rest of the save and is never offered to a vendor. Cicero
                // kept a shield through 15 denies for exactly this reason, and
                // `gemHold` was NOT the blocker (it is tested AFTER `worn` and so
                // only ever sees an UNWORN item).
                //
                // ROUTED THROUGH THE EXISTING FORCE-SELL BRANCH, not a new one: that
                // branch already sells a worn piece and its trade RemoveItem unequips
                // it on sale, which is the same mechanism the redundant-inferior and
                // blacklisted-apparel cases have used for months.
                //
                // DELIBERATELY NARROW. Only a category the declaration ACTUALLY
                // denies, only for the follower it denies it for (EquipAuthorityDenies
                // reads the `denied` mask last SENT on THAT follower's claim and
                // answers false without a claim or before a declaration has gone
                // out), and only SHIELD is mapped: Shield is the one category MFO
                // ever puts in `denied` (RefreshEquipDeclaration rule 3 --
                // roles.offHand == 2 under bWeaponStyleControl). An unmapped category
                // is left alone rather than guessed at, so widening `denied` later
                // cannot silently start selling armour through this line. gemHold is
                // untouched.
                //
                // A PLAYER-GIFTED SHIELD IS DELIBERATELY SELLABLE HERE. DECIDED BY
                // MARTH, 2026-09-22: *"Let them sell."* This is NOT an oversight and
                // NOT a bug to fix later -- it was raised as an open question before
                // this line shipped, and this is the answer.
                //
                // WHY IT NEEDS SAYING AT ALL. `IsPlayerPick` (tested a few lines
                // above, and the gate that exists precisely to keep what the player
                // put on a follower) CANNOT protect a shield: the pass that RECORDS
                // player picks -- RefreshEquipDeclaration rule 4b, ~:885 -- skips
                // shields outright (`if (!ar || ar->IsShield() || ar == pick)
                // continue;`), so no shield is ever in `g_playerPicks` for
                // `IsPlayerPick` to find. So a shield the player handed a follower who
                // has since taken up dual wielding reaches this line with no
                // player-intent protection at all, and sells. That is the intended
                // outcome: the declaration denies the Shield category, nothing can
                // ever equip it again, and a permanently unusable item on his arm is
                // worse than the gold.
                //
                // WHAT STILL PROTECTS A SHIELD, so this is bounded rather than
                // blanket: `IsStockGear` (T#69 signature gear, tested first),
                // `gemHold` and `Catalog::IsExcluded` (artifacts / quest items) all
                // run and all still stop the sale. Only an ordinary, gemless,
                // non-signature, non-excluded shield on a dual-wielding follower goes.
                // Kept on its ORIGINAL scope (review R2-3 on 56c032b): the declaration now
                // also denies Shield for archers, two-handers and pure casters, and this
                // force-sell must not sell a shield they are wearing -- only the dual
                // wielder's (roles.offHand == 2 under bWeaponStyleControl), whose off
                // hand is a weapon by decision (marth 2026-09-22 "Let them sell").
                const bool deniedWorn =
                    armo && armo->IsShield() && data.second && data.second->IsWorn() &&
                    keepRoles.offHand == 2 && Config::g_weaponStyleControl.load() &&
                    APMFBridge::EquipAuthorityDenies(fid, APMF_API::kEquipCat_Shield);
                // Force-sell also covers BLACKLISTED apparel (marth's annoyance list) --
                // never keep/wear it; sell it even while worn (RemoveItem unequips it).
                const bool forceSell = redundantInferior || deniedWorn ||
                                       (armo && IsBlacklistedApparel(armo));
                // OFF-ROLE LAUNCHER (marth 2026-10-18: "off-role weapons go to SELL"): roles come from
                // class / perks / gambits, never from what is carried, so a bow/crossbow outside the
                // ranged role (or outside the chosen ammo family) is no loadout weapon -- it sells,
                // unless the protections below (stock gear, relic, player-given, quest, socketed) hold.
                // doRanged as the loot judge takes it (mageMode && !wantsRanged -> none).
                // (Off-role MELEE is not decided here: its keep bucket lives in SwapUp.cpp ComputeKeepSet.)
                // The caster clause is the NARROW MFO-B24 mageMode the keep set and the loot judge use
                // (SwapUp.cpp ComputeKeepSet / BuildEquipmentContext), NOT buy's broad IsCasterFollower: an
                // explicit Ranged-class follower with a heal gambit keeps his bow (else sell/loot loop).
                const bool offRoleLauncher = OffRoleLauncher(gates, keepRoles, weap);
                const bool unworn = !(data.second && data.second->IsWorn());
                // Harbinger EquipWeapon / EquipArmor = 0 for MFO (block above): an unworn upgrade is not kept.
                const bool weapCannotEquip = WeapCannotEquip(gates, weap, unworn);
                // Review F2: with "Wear helmets" OFF every helmet he CARRIES stays in the bag (86e3phy41, marth 10-12).
                const bool armoCannotEquip = ArmoCannotEquip(gates, armo, unworn);
                if (weap && keepWeapons.count(obj) && !offRoleLauncher) {
                    if (!weapCannotEquip) { sdiag(obj, "keepWeap"); continue; }     // loadout weapon, not junk
                    sdiag(obj, "keepWeap bypassed: Harbinger EquipWeapon is 0 for MFO, an unworn upgrade sells");
                }
                if (armo && IsPlayerPick(fid, obj->GetFormID())) { sdiag(obj, "playerPick"); continue; }   // the player put it on him: keep, never sell (round 3)
                if (armo && keepArmor.count(obj) && !forceSell) {   // #21 best-in-slot (a worn redundant/blacklisted piece bypasses -> sells)
                    if (!armoCannotEquip) { sdiag(obj, "keepArmor"); continue; }
                    sdiag(obj, armo->IsShield() ? "keepArmor bypassed: Harbinger EquipWeapon is 0 for MFO, an unworn shield sells"
                                                : "keepArmor bypassed: Harbinger EquipArmor is 0 for MFO, an unworn upgrade sells");
                }
                RE::BGSKeywordForm* kwf = weap
                    ? static_cast<RE::BGSKeywordForm*>(weap)
                    : static_cast<RE::BGSKeywordForm*>(armo);
                auto* entry = data.second.get();
                if (forceSell)                                                                  // redundant/blacklisted/declaration-denied worn -> sell (RemoveItem unequips it)
                    sdiag(obj, deniedWorn ? "force-sell (worn, category DENIED by our own declaration)"
                                          : "force-sell");
                else if (entry && entry->IsWorn())          { sdiag(obj, "worn"); continue; }     // never sell worn gear
                // MEO-AWARE (bMeoAwareGems + MEO): a socketed item NEVER sells, not even as-is on v2 --
                // GemRules strips it through MEO and holds it until it reads gem-free. OFF: legacy gemHold.
                if (GemRules::Active() ? GemRules::CheckRemovalCached(a_follower, obj, "sale", GemRules::Reason::Sale, &saleTouched) == GemRules::Verdict::Held
                                       : gemHold(entry, obj->GetFormID()))
                                                            { sdiag(obj, "gemHold"); continue; }  // ungem-then-sell (v3) / protect (v2)
                if (Catalog::IsExcluded(obj->GetFormID()))  { sdiag(obj, "excluded"); continue; } // #3 artifacts/quest
                // #21 sell price: the BASE instance value; the per-vendor unit price is Apply(base, quote.sell) below (R2).
                const std::int32_t baseVal = entry ? entry->GetValue() : 0;
                // OFF-CLASS STORAGE (feat/offclass-storage, ClickUp 86e3t212u): a piece every protection above let through, that
                // belongs to a class he mastered or one ahead on his tree line and that the economy says is worth keeping, goes
                // to his storage chest instead of the vendor (logistics/Storage.cpp; the move is its service tick's). A force-sell
                // row (worn redundant / blacklisted / denied) is never storage's.
                std::int32_t rowCount = static_cast<std::int32_t>(data.first);
                if (!forceSell) {
                    if (const std::int32_t held = Storage::HoldFromSale(a_follower, a_state, obj, entry, rowCount, baseVal); held > 0) {
                        if (held >= rowCount) { sdiag(obj, "storage (off-class piece kept for a planned class)"); continue; }
                        rowCount -= held;
                    }
                }
                sellCandidates.push_back(SellCandidate{
                    obj, rowCount,
                    baseVal,
                    armo && IsJewelryPiece(armo), kwf, "SELL" });
            }
            // An item the sale path no longer considers is no longer on its way out: let go of its hold.
            GemRules::ReleaseHoldsExcept(fid, GemRules::Reason::Sale, saleTouched);
            // OBSOLETE AMMO -- THE SWAP-UP RULE (86e3ebfu3, logistics/SwapUp.cpp;
            // marth: "lower arrows are worthless when better ones are available ...
            // slated for sale when obsolete"). Per kind the follower is judged on
            // (UsesAmmoKind: his ranged kind -- a gambit alone is not use), every
            // stack ranked STRICTLY below his cutoff is offered; a higher stack is
            // never obsolete while a lower one is kept. Worn / special (explosion or
            // enchanted) / player-picked / signature / quest / excluded / bound ammo
            // is pinned by HeldAmmo and never offered.
            // PRICE FLOOR 1: Papyrus pays a whole-gold UNIT price and skips a row
            // whose unit is 0, and an Iron Arrow (value 1) at the speech-0 fraction
            // (0.30) rounds to 0 -- the very stack marth named would never sell.
            // So an obsolete ammo row sells for at least 1g a unit (at most <1g per
            // arrow above the speech-scaled price).
            // Does he carry a weapon that fires this kind (a crossbow for bolts, a bow for
            // arrows)? Any count, worn or not.
            // THE AMMO ROW'S KEYWORDS (field 0928c; MFO-B116 was this, not a VR-only
            // edge). CommonLib is built with SE + AE + VR on (the fork's CMakeLists
            // ENABLE_SKYRIM_* default ON, the port overrides none), and under that
            // configuration TESAmmo's C++ class derives only TESValueForm
            // (RE/T/TESAmmo.h, the #else branch), so TESForm::As<BGSKeywordForm>() --
            // FormTraits' is_convertible static cast -- returns NULLPTR for every ammo
            // form. VendorTrades(null) then refused every ammo row as 'vendor-filter'
            // (Adelinda's bolts, 148 times at four blacksmiths whose VendorItemsBlacksmith
            // list carries VendorItemArrow). TESAmmo::AsKeywordForm() reads the keyword
            // form at the runtime's own offset (REL::RelocateMember 0xF8 SE/AE, 0xE8 VR).
            const auto AmmoKeywords = [](RE::TESBoundObject* a_obj) -> RE::BGSKeywordForm* {
                if (auto* am = a_obj ? a_obj->As<RE::TESAmmo>() : nullptr) return am->AsKeywordForm();
                return a_obj ? a_obj->As<RE::BGSKeywordForm>() : nullptr;
            };
            const auto carriesLauncherFor = [a_follower](bool a_bolt) {
                for (auto& [obj, data] : InvSnap::Items(a_follower)) {
                    if (!obj || data.first <= 0) continue;
                    auto* w = obj->As<RE::TESObjectWEAP>();
                    if (w && (a_bolt ? w->IsCrossbow() : w->IsBow())) return true;
                }
                return false;
            };
            for (const bool bolt : { false, true }) {
                const bool usesKind = UsesAmmoKind(&a_state, keepRoles, bolt);
                // OFF-KIND AMMO SELLS (marth 2026-09-28; field: Adelinda, a bow user,
                // carried 158 bolts that were never offered): a follower who carries NO
                // weapon of this ammo kind (no crossbow for bolts, no bow for arrows)
                // sells it: every stack HeldAmmo does not pin (worn / special / signature /
                // player-picked / quest / excluded / museum stays). One who carries such a
                // weapon keeps the swap-up rule below unchanged, used or not. Sell side
                // only: the loot and buy judges (AmmoKeepTarget's callers) are untouched.
                // So that the UNCHANGED buy side (an enabled "<kind> below N" rule buys up
                // to N whatever he carries -- the seeded arrows rule sits on every
                // follower) and this sale never trade the same rounds back and forth, he
                // keeps the best N such a rule asks for and sells the lower tiers
                // (ObsoleteHeldAmmo at target N, the swap-up ladder's own cut); with no
                // such rule, everything unpinned sells.
                if (!usesKind && !carriesLauncherFor(bolt)) {
                    const char* cond = bolt ? Vocab::kCondSelfOutOfBolts : Vocab::kCondSelfOutOfArrows;
                    float ruleN = 0.0f;
                    for (const auto& g : a_state.logistics())
                        if (g.enabled && g.conditionOpcode == cond) ruleN = std::max(ruleN, g.conditionParam);
                    const int keepN = static_cast<int>(std::ceil(ruleN));
                    std::vector<AmmoStack> offKind = keepN > 0 ? ObsoleteHeldAmmo(a_follower, bolt, keepN)
                                                               : HeldAmmo(a_follower, bolt);
                    for (const auto& s : offKind) {
                        if (s.pinned || s.count <= 0) continue;
                        if (IsSilverAmmo(s.obj ? s.obj->As<RE::TESAmmo>() : nullptr)) continue;   // the silver slot's (86e3p2gp9): never sold
                        sellCandidates.push_back(SellCandidate{
                            s.obj, s.count, s.value, false, AmmoKeywords(s.obj),
                            "SELL (off-kind ammo: no weapon fires it)", true });
                    }
                    continue;
                }
                int target = AmmoKeepTarget(&a_state, bolt, usesKind);
                if (target <= 0) continue;
                if (Town::IausOn(a_state)) target = std::max(target, Town::AmmoTarget(a_follower, a_state, bolt));   // town redo T1: keep what town restocks to
                for (const auto& s : ObsoleteHeldAmmo(a_follower, bolt, target)) {
                    sellCandidates.push_back(SellCandidate{
                        s.obj, s.count, s.value, false, AmmoKeywords(s.obj),
                        "SELL (obsolete ammo)", true });
                }
            }
            // OBSOLETE BUFF POTIONS -- THE RANKED KEEP's sell half (marth 2026-11-30, his pick "Rank + sell displaced": "Rank types by usefulness like
            // arrows, take a better type at the cap, and sell the displaced potions at a vendor"; iaus/LootNeed.h BuffObsolete via LootNeed.cpp
            // ObsoleteBuffPotions). The potions ranked below his buff-potion weight cap are offered here, exactly as obsolete ammo is above. Buff POTIONS
            // only (never food, poison, a restore potion, a soul gem or a gem: "Gems should not be sold"); a quest instance, a catalog exclusion, a museum relic
            // he covers (Lotd::HoldFromSale), a relic the player gave him (PlayerGiven::IsPlayerGiven) and each
            // useful type's small carry target are pinned there and never offered. The vendor's keyword filter and the stolen split below apply as to
            // any row. Empty unless IAUS looting is on for him (the aim and the cap are IAUS looting's).
            // review F3: the fresh inventory read only when a vendor is in reach (no vendor = no sale this scan).
            if (!living.empty())
            for (const auto& ob : ObsoleteBuffPotions(a_follower, a_state)) {
                if (!ob.obj || ob.count <= 0) continue;
                auto* alc = ob.obj->As<RE::AlchemyItem>();
                if (!alc) continue;
                sellCandidates.push_back(SellCandidate{
                    ob.obj, ob.count, std::max<std::int32_t>(alc->GetGoldValue(), 0), false, static_cast<RE::BGSKeywordForm*>(alc),
                    "SELL (obsolete buff potion: ranked below his potion weight cap)" });
            }
            // Highest-value first: the vendor's barter gold is limited (field log:
            // sale total often > vendor gold), so sell the most valuable junk first
            // to convert the most worth per visit. Papyrus caps at the chest's gold.
            // Sorted ONCE here -- a per-vendor VEND-filter pass over this list (below)
            // is a stable subset-select, so the filtered result stays sorted too.
            std::sort(sellCandidates.begin(), sellCandidates.end(),
                      [](const auto& a, const auto& b) { return a.price > b.price; });
            // R6 THE STOLEN SPLIT (design 1.c): MFO_Trade.psc never checks the stolen flag and RemoveItem(form, n) cannot choose WHICH
            // copy leaves, so a base form is classified by ALL its copies: none stolen -> a NORMAL row, every copy stolen -> a FENCE
            // row, a mix -> sold nowhere. Stolen goods reach a fence ONLY, and a fence takes nothing else (the vendor loop below).
            {
                const auto stolenOf = ErrandShops::ClassifyStolen(a_follower);
                for (auto& c : sellCandidates)
                    if (const auto it = stolenOf.find(c.obj); it != stolenOf.end()) c.stolen = it->second;
            }
            // F2: the candidates that PASSED every follower-side guard (the per-item exclusions above are the other half of the picture).
            if (diag)
                for (const auto& c : sellCandidates)
                    spdlog::info("[sell] {:08X} '{}' -> CANDIDATE x{} ({}g base, {}{})", fid, c.obj && c.obj->GetName() ? c.obj->GetName() : "?",
                                 c.count, c.price, c.passTag,
                                 c.stolen == ErrandShops::Stolen::All ? ", stolen" : c.stolen == ErrandShops::Stolen::Mixed ? ", mixed stolen" : "");

            // BUY NEEDS: each supply gambit BELOW its threshold -> the category
            // + how many MORE to acquire. Papyrus enumerates the vendor's ACTUAL
            // stock and TradeBridge::PlanBuy matches it to these (best affordable
            // first, capped at quota + purse). Native can't pre-name the stock --
            // the field log proved guessing gives stock=0 -- so it names the
            // NEED and lets the enumeration find the match.
            std::vector<TradeBridge::NeedCat> needs;
            auto addNeed = [&](TradeBridge::NeedCat::Kind a_kind, int have, int want) {
                if (have < want) needs.push_back({ static_cast<std::int32_t>(a_kind),
                                                   static_cast<std::int32_t>(want - have) });
            };
            // IAUS TOWN (town redo T1, logistics/TownPlan.cpp): his stock against his restock target replaces the supply gambit rows here (Sentient AI
            // not read). bIausTown=0 (or bIausAvailable=0): the gambit-row loop below, unchanged.
            if (Town::IausOn(a_state)) needs = Town::Needs(a_follower, a_state, a_planOut != nullptr);
            else
            for (const auto& g : a_logistics) {
                if (!g.enabled) continue;
                const auto& c    = g.conditionOpcode;
                const int   want = static_cast<int>(g.conditionParam);
                if      (c == Vocab::kCondSelfLowHealthPotion)  addNeed(TradeBridge::NeedCat::kPotHealth,  CountPotions(a_follower, RE::ActorValue::kHealth),  want);
                else if (c == Vocab::kCondSelfLowStaminaPotion) addNeed(TradeBridge::NeedCat::kPotStamina, CountPotions(a_follower, RE::ActorValue::kStamina), want);
                else if (c == Vocab::kCondSelfLowMagickaPotion) addNeed(TradeBridge::NeedCat::kPotMagicka, CountPotions(a_follower, RE::ActorValue::kMagicka), want);
                else if (c == Vocab::kCondSelfOutOfArrows)      addNeed(TradeBridge::NeedCat::kArrows,     ArrowCount(a_follower),                             want);
                else if (c == Vocab::kCondSelfOutOfBolts)       addNeed(TradeBridge::NeedCat::kBolts,      BoltCount(a_follower),                              want);
            }

            if (a_planOut) {   // F2: the follower's needs, once per plan (an empty vector means no supply rule is below its threshold)
                std::string nl;
                for (const auto& n : needs) nl += std::format("{}kind{}x{}", nl.empty() ? "" : ", ", n.kind, n.quota);
                spdlog::info("[econ] {:08X} plan needs: {} | sell candidates {} | purse {}g", fid, nl.empty() ? "none" : nl, sellCandidates.size(), purse);
            }

            // R5 TRIP PARTITION (EconomyErrandExecute, a physical stop's give beat): this stop serves only its share of the trip --
            // the need kinds, the gear / tome wishes and the ammo swap-up the planner gave it -- and spends at most what the trip
            // purse has left. Live counts and prices are still read here (he is loaded; his inventory changed since the plan).
            if (a_share) {
                std::erase_if(needs, [&](const TradeBridge::NeedCat& n) {
                    return n.kind < 0 || n.kind >= 32 || !((a_share->needKinds >> n.kind) & 1u);
                });
                buy.buyGear     = buy.buyGear && a_share->buy.buyGear;
                buy.buyTomes    = buy.buyTomes && a_share->buy.buyTomes;
                buy.ammoUpgrade = buy.ammoUpgrade && a_share->buy.ammoUpgrade;
                if (!a_share->wishMaterials) buy.smithMats.clear();   // R8: the materials ride the ONE stop the planner gave them to
            }
            if (a_purseCap >= 0) purse = std::min(purse, a_purseCap);
            // MISSED SELLS (b): a candidate this stop's share does not list is reported to the caller, which knows the rest of the trip (the vendor
            // filter below is NOT applied: the item may be one this very vendor refuses, e.g. armor at a weapon seller, and still be sellable elsewhere).
            if (a_share && a_errand)
                for (const auto& c : sellCandidates)
                    if (c.obj && c.count > 0 && c.stolen != ErrandShops::Stolen::Mixed &&
                        std::none_of(a_share->sell.begin(), a_share->sell.end(), [&](const TradeBridge::SellRow& s) { return s.obj == c.obj; }))
                        a_errand->unplanned.push_back(c.obj->GetFormID());

            // CANDIDATES: the loaded vendor actors above, plus (errand PLAN only) faction-only shops.
            struct ProbeVendor { RE::NiPointer<RE::Actor> keep; RE::Actor* vendor = nullptr; RE::TESFaction* fac = nullptr; };
            std::vector<ProbeVendor> pvs;
            for (auto& h : living) {
                auto  ptr    = h.get();
                auto* vendor = ptr.get();
                if (!vendor) continue;

                // First vendor faction that actually offers services. rank < 0
                // is a runtime REMOVAL (ExtraFactionChanges) -- skip it.
                RE::TESFaction* fac = nullptr;
                vendor->VisitFactions([&](RE::TESFaction* a_fac, std::int8_t a_rank) {
                    if (!a_fac || a_rank < 0) return false;
                    if (a_fac->IsVendor() && a_fac->OffersServices()) { fac = a_fac; return true; }
                    return false;
                });
                if (!fac) continue;
                pvs.push_back({ ptr, vendor, fac });
            }
            if (a_shops)
                for (const auto& sh : *a_shops) {
                    if (!sh.fac) continue;
                    auto sp = sh.vendor.get();   // null = the vendor is not loaded (the order is built for the faction's chest)
                    pvs.push_back({ sp, sp.get(), sh.fac });
                }

            for (auto& pv : pvs) {
                auto* vendor = pv.vendor;
                auto* fac    = pv.fac;
                // The pair key / SkipTrade / log identity: the vendor actor, or the FACTION for a shop whose vendor is not loaded.
                const RE::FormID vendorKey = vendor ? vendor->GetFormID() : fac->GetFormID();
                const std::string shopPlaceName = ShopDisplayName(fac, vendor ? vendor->GetFormID() : 0u);   // the one shop name: place -> chest cell -> "<vendor>'s stall" -> faction FULL
                const char* vendorName = !shopPlaceName.empty() ? shopPlaceName.c_str() : (vendor && vendor->GetName() ? vendor->GetName() : "?");

                // Per-(follower,vendor) log cooldown (60 s).
                const auto pairKey = (static_cast<std::uint64_t>(fid) << 32) | vendorKey;
                if (!a_errand) {   // errand mode: the errand's own planner cadence replaces this one
                    auto& pn = g_econPair[pairKey];
                    if (pn.time_since_epoch().count() != 0 && a_now < pn) continue;
                    pn = a_now + std::chrono::seconds(12);   // per-(follower,vendor) retry cadence (was 60s, then 20)
                }

                const auto& vv   = fac->vendorData.vendorValues;
                auto*       vend = fac->vendorData.vendorSellBuyList;

                // Only a chest that is a real container REFR (has a base
                // TESContainer) is even a candidate -- a malformed merchant link
                // (fake vendor faction) has none. But we NO LONGER read its
                // inventory natively: GetInventory on an unpopulated merchant chest
                // CTDs on any thread (§0.37). The chest read moves to Papyrus.
                auto* chest = fac->vendorData.merchantContainer;
                if (!chest || !chest->GetContainer()) continue;
                // R6: a fence is visited only on a town errand, where the catalog gates (fence perk + its own conditions) ran. The legacy
                // proximity scan has no such gate and used to hand a fence every row: it skips fences now.
                if (!a_errand && ErrandShops::IsFence(fac)) continue;

                // VEND-FILTER PASS: the one thing that legitimately varies per
                // vendor -- apply this vendor's buy/sell keyword list (and the
                // merchant-perk bypass) to the shared, already-sorted candidate
                // list. #21 merchant-perk bypass: a "sell anything" follower
                // ignores the vendor's VEND filter (like the player); otherwise
                // the filter holds.
                // R2: this follower's price for THIS vendor (Speech + perks, cached; Pricing.h). Resolved after the
                // chest checks so only an evaluated vendor costs a lookup. The vendor key is the actor, else the shop.
                const Pricing::Quote quote = Pricing::Resolve(a_follower->GetHandle(),
                                                              vendor ? vendor->GetHandle() : RE::ActorHandle{}, vendorKey);
                // ONE quote per trade: while the follower is loaded and the first perk-adjusted value for this pair is
                // still being computed on the main thread, DEFER this vendor one cycle instead of pricing the sell rows
                // Speech-only (the refresh is already Posted; the next scan / plan finds the cache). Not a fallback:
                // an UNLOADED follower never defers and its line says Speech-only. A LOADED follower defers for EVERY
                // shop, vendor actor or not (Pricing::Resolve keys the pair on the faction when no actor is loaded). In
                // errand plan mode the deferral is COUNTED (ErrandProbe::deferred) and the planner (Errand.cpp TryStart)
                // waits and re-plans, so a shop is never silently dropped from a committed trip (town run 3, 2026-10-20).
                if (quote.refreshPending) {
                    if (!a_errand) g_econPair[pairKey] = a_now;   // undo this scan's 12 s pair cooldown: retry on the next scan
                    else if (a_errand->mode == ErrandProbe::Mode::kPlan) ++a_errand->deferred;
                    continue;
                }
                std::vector<TradeBridge::SellRow> sell;
                sell.reserve(sellCandidates.size());
                const bool pureFence = ErrandShops::IsFence(fac);
                for (auto& c : sellCandidates) {
                    // R6: a fence takes only all-stolen bases; every other vendor takes only bases with no stolen copy; mixed -> nowhere.
                    if (c.stolen == ErrandShops::Stolen::Mixed) { ErrandShops::NoteMixed(a_follower, c.obj); sdiag(c.obj, "mixed stolen/normal copies"); continue; }
                    if (pureFence != (c.stolen == ErrandShops::Stolen::All)) { sdiag(c.obj, pureFence ? "not stolen (fence)" : "stolen (not a fence)"); continue; }
                    // v2.7.1: an unnamed or zero-value object is never a sell row (a quest / script leftover the vendor cannot price).
                    if (const char* nm = c.obj ? c.obj->GetName() : nullptr; !nm || !*nm) { sdiag(c.obj, "unnamed"); continue; }
                    if (c.price <= 0 && !c.minOne) { sdiag(c.obj, "zero value"); continue; }
                    if (!sellAnything && !VendorTrades(vend, vv.notBuySell, c.kwf)) {
                        sdiag(c.obj, "vendor-filter"); continue;
                    }
                    if (diag) sdiag(c.obj, c.passTag);
                    const std::int32_t unit = Pricing::Apply(c.price, quote.sell);
                    sell.push_back(TradeBridge::SellRow{ c.obj, c.count, c.minOne ? std::max<std::int32_t>(1, unit) : unit,
                                                         c.jewelry });
                }
                if (a_share)   // R5: only the objects the trip planner gave THIS stop (another stop pays more for the rest)
                    std::erase_if(sell, [&](const TradeBridge::SellRow& r) {
                        return std::none_of(a_share->sell.begin(), a_share->sell.end(),
                                            [&](const TradeBridge::SellRow& s) { return s.obj == r.obj; });
                    });

                // NO EMPTY TRADES (marth 2026-09-28; TradeBridge::SkipTrade): never
                // dispatch again to a vendor whose last trade with him moved nothing
                // while nothing changed (purse, needs, sell rows, the chest's last-seen
                // gold) until the vendor restocks, and never when there is nothing to buy
                // and no row that gold can pay for. A skip stamps NOTHING: no g_econTrade
                // window, so the [T] glyph (IsTrading) stays dark; the next vendor is tried.
                const std::uint64_t sig = TradeBridge::TradeSignature(purse, needs, sell, buy.smithMats);
                auto* cal = RE::Calendar::GetSingleton();
                const float daysNow = cal ? cal->GetDaysPassed() : 0.0f;
                const bool buyWishes = purse > 0 && (buy.buyGear || buy.buyMageApparel || buy.buyTomes || !buy.smithMats.empty());
                if (std::string why; TradeBridge::SkipTrade(fid, vendorKey, chest->GetFormID(), sig, daysNow,
                                                            buyWishes, sell, needs, why)) {
                    if (!why.empty())
                        spdlog::info("[econ] {:08X} @ '{}': trade SKIPPED -- {}", fid, vendorName, why);
                    if (a_planOut) {
                        ErrandPlanned pl;
                        pl.vendorKey = vendorKey; pl.faction = fac->GetFormID(); pl.chest = chest->GetFormID(); pl.skipped = true;
                        a_planOut->push_back(std::move(pl));
                    }
                    if (a_errand) {   // evaluated, SkipTrade said no (the empty-trade memo / nothing to do here)
                        ErrandProbe::Verdict v;
                        v.vendor = vendorKey;
                        v.chest = chest->GetFormID();
                        v.evaluated = true;
                        v.skipped = true;
                        a_errand->verdicts.push_back(v);
                    }
                    continue;
                }
                // TOWN ERRAND PLAN: report what this vendor would take / give; dispatch nothing (the errand decides).
                if (a_errand && a_errand->mode == ErrandProbe::Mode::kPlan) {
                    if (a_planOut) {   // the ORDER, built NOW while the follower is loaded, for the simulation to replay
                        ErrandPlanned pl;
                        pl.vendorKey = vendorKey; pl.faction = fac->GetFormID(); pl.chest = chest->GetFormID();
                        pl.sellRows = static_cast<int>(sell.size());
                        for (const auto& r : sell) pl.sellValue += static_cast<std::int64_t>(r.value) * std::max<std::int32_t>(r.count, 0);
                        for (const auto& n : needs) pl.needKinds |= (1u << n.kind);
                        pl.wishGear = purse > 0 && buy.buyGear;
                        pl.wishApparel = purse > 0 && buy.buyMageApparel;
                        pl.wishTome = purse > 0 && buy.buyTomes;
                        pl.wishMaterials = purse > 0 && !buy.smithMats.empty();
                        pl.purse = purse;
                        pl.chestGold = TradeBridge::LastSeenChestGold(chest->GetFormID());
                        pl.sell = sell; pl.needs = needs; pl.buy = buy; pl.sig = sig; pl.daysNow = daysNow; pl.quote = quote;
                        a_planOut->push_back(std::move(pl));
                        continue;
                    }
                    ErrandProbe::Verdict v;
                    v.vendor = vendorKey;
                    v.chest = chest->GetFormID();
                    v.evaluated = true;
                    v.sellRows = static_cast<int>(sell.size());
                    for (const auto& r : sell) v.sellValue += static_cast<std::int64_t>(r.value) * std::max<std::int32_t>(r.count, 0);
                    for (const auto& n : needs) v.needKinds |= (1u << n.kind);
                    v.wishGear = purse > 0 && buy.buyGear;
                    v.wishApparel = purse > 0 && buy.buyMageApparel;
                    v.wishTome = purse > 0 && buy.buyTomes;
                    v.purse = purse;
                    v.chestGold = TradeBridge::LastSeenChestGold(chest->GetFormID());
                    a_errand->verdicts.push_back(v);
                    continue;
                }
                // Only burn the cooldown + stop scanning if a trade ACTUALLY
                // dispatched (Fable audit #8): a chest already busy with another
                // follower's order, or the bridge being down, must not cost this
                // follower its 8 s window -- try the next vendor / next scan.
                if (TradeBridge::VendorTrade(a_follower, vendor, chest,
                                             std::move(sell), needs, purse, buy, sig, daysNow, 0, &quote)) {
                    g_econTrade[fid] = a_now + std::chrono::seconds(8);
                    if (a_errand) a_errand->dispatched = true;
                    else Town::NoteRestock(fid);   // town redo T1 (review F6): a proximity trade is a restock; marked at dispatch, before its goods can land
                    break;
                }
            }   // for (candidate vendors)
        }

        void EconomyProbe(RE::Actor* a_follower, const FollowerState& a_state,
                          Clock::time_point a_now, ErrandProbe* a_errand) {
            EconomyProbeImpl(a_follower, a_state, a_now, a_errand, nullptr, nullptr);
        }

        // TOWN ERRAND PLAN (logistics/Errand.cpp): evaluate every candidate -- loaded vendor actors AND faction-only shops
        // -- with the same code a trade uses and hand back one ErrandPlanned each, order included. Dispatches nothing.
        void EconomyErrandPlan(RE::Actor* a_follower, const FollowerState& a_state, Clock::time_point a_now,
                               const std::vector<ErrandShop>& a_shops, std::vector<ErrandPlanned>& a_out, int* a_deferred) {
            ErrandProbe probe;
            probe.mode = ErrandProbe::Mode::kPlan;
            EconomyProbeImpl(a_follower, a_state, a_now, &probe, &a_shops, &a_out);
            if (a_deferred) *a_deferred = probe.deferred;
        }

        // LIVE NEED RE-CHECK (2026-10-26, logistics/Errand.cpp PlanLiveNeeds): the SAME supply rule EconomyProbeImpl's BUY NEEDS block applies (each enabled
        // supply gambit below its threshold -> the kind + how many MORE), read from his live inventory, plus his live gold (Gold001 summed from
        // GetInventory, as the probe's purse). Reads nothing else; the follower must be LOADED (the caller checks).
        void EconomyLiveSupplyNeeds(RE::Actor* a_follower, const FollowerState& a_state, std::vector<TradeBridge::NeedCat>& a_out, int& a_gold) {
            a_out.clear();
            a_gold = 0;
            if (!a_follower) return;
            if (!InvSnap::Ready(a_follower)) return;   // INVARIANTS #84: nothing here is decided, confirmed or pruned on an unread pack (never inside a tick for a party member: the tick gate) (no need and no gold: nothing is bought)
            for (auto& [obj, data] : InvSnap::Items(a_follower))
                if (obj && data.first > 0 && obj->GetFormID() == 0x0000000F) a_gold += static_cast<int>(data.first);
            if (Town::IausOn(a_state)) { a_out = Town::Needs(a_follower, a_state, false); return; }   // IAUS TOWN (T1): the SAME rule as the probe's needs block
            const auto addNeed = [&](TradeBridge::NeedCat::Kind a_kind, int have, int want) {
                if (have < want) a_out.push_back({ static_cast<std::int32_t>(a_kind), static_cast<std::int32_t>(want - have) });
            };
            for (const auto& g : a_state.logistics()) {
                if (!g.enabled) continue;
                const auto& c    = g.conditionOpcode;
                const int   want = static_cast<int>(g.conditionParam);
                if      (c == Vocab::kCondSelfLowHealthPotion)  addNeed(TradeBridge::NeedCat::kPotHealth,  CountPotions(a_follower, RE::ActorValue::kHealth),  want);
                else if (c == Vocab::kCondSelfLowStaminaPotion) addNeed(TradeBridge::NeedCat::kPotStamina, CountPotions(a_follower, RE::ActorValue::kStamina), want);
                else if (c == Vocab::kCondSelfLowMagickaPotion) addNeed(TradeBridge::NeedCat::kPotMagicka, CountPotions(a_follower, RE::ActorValue::kMagicka), want);
                else if (c == Vocab::kCondSelfOutOfArrows)      addNeed(TradeBridge::NeedCat::kArrows,     ArrowCount(a_follower),                             want);
                else if (c == Vocab::kCondSelfOutOfBolts)       addNeed(TradeBridge::NeedCat::kBolts,      BoltCount(a_follower),                              want);
            }
        }

        // R5: one STOP of a trip, on screen (the give beat, logistics/Errand.cpp): the probe in execute mode with the stop's share.
        void EconomyErrandExecute(RE::Actor* a_follower, const FollowerState& a_state, Clock::time_point a_now,
                                  ErrandProbe& a_probe, const ErrandPlanned* a_share, int a_purseCap) {
            EconomyProbeImpl(a_follower, a_state, a_now, &a_probe, nullptr, nullptr, a_share, a_purseCap);
        }
    // ── #21 economy GEAR/TOME buy helpers (see Logistics.h) ─────────────────────
    // Thin wrappers over the anon-namespace loot judge, callable from the VM-side
    // buy planner (TradeBridge::PlanBuy) so buy and loot classify gear identically.
    int WeaponBuyClass(RE::WEAPON_TYPE a_type) {
        return static_cast<int>(WeaponClassOf(a_type));   // WepClass: 0=1H 1=2H 2=Ranged 3=Other
    }

    float WeaponBuyScore(RE::TESObjectWEAP* a_weap, int a_preferKinds, const std::array<float, 9>& a_perkKind) {
        WeaponRoles r;
        r.preferKinds = static_cast<std::uint16_t>(a_preferKinds);
        r.perkKind    = a_perkKind;
        return WeaponScore(r, a_weap);   // the loot judge's own score, same bias
    }

    int SpellSchoolBit(RE::SpellItem* a_spell) {
        if (!a_spell) return -1;
        const auto* eff  = a_spell->GetCostliestEffectItem();
        const auto* mgef = eff ? eff->baseEffect : nullptr;
        if (!mgef) return -1;
        // SAME 5-school order TargetMagicSchool tallies in (its kSchools array):
        // 0 Alteration, 1 Conjuration, 2 Destruction, 3 Illusion, 4 Restoration.
        // Read from the MGEF "Magic Skill" (associatedSkill), the school field the
        // spell side already trusts (TargetMagicSchool).
        switch (mgef->data.associatedSkill) {
        case RE::ActorValue::kAlteration:  return 0;
        case RE::ActorValue::kConjuration: return 1;
        case RE::ActorValue::kDestruction: return 2;
        case RE::ActorValue::kIllusion:    return 3;
        case RE::ActorValue::kRestoration: return 4;
        default:                            return -1;
        }
    }

    // ── VILLAIN-CODED APPAREL (mage buy path only) ──────────────────────────────
    // The modded list's priciest clothing is necromancer / black-mage regalia, so a
    // value-driven buy would make every mage follower converge on evil robes (marth).
    // A mage NEVER buys a villain-coded robe unless the follower is itself a
    // necromancer (detected PRINCIPLED, by a Reanimate cast gambit -- see
    // EconomyProbe/isNecromancer, never by name). Match is case-insensitive over the
    // EditorID OR the full (display) name. EDIT THIS ONE LIST to extend the coding.
    static bool IsVillainCodedApparel(RE::TESObjectARMO* a_armo) {
        static constexpr const char* kVillainWords[] = {
            "necromancer", "black mage", "blackmage", "black robe",
        };
        if (!a_armo) return false;
        const char* ed   = a_armo->GetFormEditorID();
        const char* name = a_armo->GetFullName();
        for (const char* w : kVillainWords)
            if (ContainsNoCase(ed, w) || ContainsNoCase(name, w)) return true;
        return false;
    }

    // Which SCHOOL, if any, this apparel/jewelry piece's enchantment fortifies
    // (first beneficial school-boost effect, else a school-tagged keyword), or
    // kNone for plain / non-school pieces. Reuses EffectBoostSchool/SchoolFromKeywords
    // -- the same enchant reader the loot judge trusts. For the strict-school filter.
    static RE::ActorValue ApparelFortifiedSchool(RE::TESObjectARMO* a_armo) {
        if (!a_armo) return RE::ActorValue::kNone;
        if (const auto* ench = a_armo->formEnchanting) {
            for (const auto* e : ench->effects) {
                const auto* mgef = e ? e->baseEffect : nullptr;
                if (!mgef) continue;
                using Flag = RE::EffectSetting::EffectSettingData::Flag;
                if (mgef->data.flags.any(Flag::kDetrimental) ||
                    mgef->data.flags.any(Flag::kHostile)) continue;   // a curse is not a fortify
                if (auto s = EffectBoostSchool(mgef); s != RE::ActorValue::kNone) return s;
            }
        }
        return SchoolFromKeywords(a_armo);
    }

    // The LOGICAL mage-apparel slot a candidate occupies, or -1 if it is not a
    // dress-up slot: 0 head (hat/hood/circlet), 1 body (robe), 2 hands (gloves),
    // 3 feet (shoes/boots), 4 ring, 5 amulet. A mage treats jewelry as apparel
    // (marth), and a circlet counts as head whether the catalog flags it clothing
    // or jewelry. Body/hands/feet win over the head bits an item may also carry.
    int MageClothingSlot(RE::TESObjectARMO* a_armo) {
        if (!a_armo) return -1;
        using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
        const auto mask = static_cast<std::uint32_t>(a_armo->GetSlotMask());
        auto has = [&](Slot s) { return (mask & static_cast<std::uint32_t>(s)) != 0; };
        if (has(Slot::kBody))  return 1;
        if (has(Slot::kHands)) return 2;
        if (has(Slot::kFeet))  return 3;
        if (has(Slot::kRing))  return 4;
        if (has(Slot::kAmulet)) return 5;
        if (has(Slot::kHead) || has(Slot::kHair) || has(Slot::kCirclet)) return 0;
        return -1;
    }

    // The LOGICAL rated-armor slot: 0 head, 1 body, 2 hands, 3 feet, 4 shield,
    // -1 none. Body wins over the head bits a suit may also carry. HEAD is the
    // three-bit IsHeadSlotMask (Head/Hair/Circlet) -- a kHead-only test missed
    // every vanilla helmet (31+42, no 30), see Logistics_internal.h.
    int ArmorBuySlot(RE::TESObjectARMO* a_armo) {
        if (!a_armo) return -1;
        using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
        const auto mask = static_cast<std::uint32_t>(a_armo->GetSlotMask());
        auto has = [&](Slot s) { return (mask & static_cast<std::uint32_t>(s)) != 0; };
        if (has(Slot::kBody))   return 1;
        if (IsHeadSlotMask(mask)) return 0;
        if (has(Slot::kHands))  return 2;
        if (has(Slot::kFeet))   return 3;
        if (has(Slot::kShield)) return 4;
        return -1;
    }

    bool IsHelmetPiece(RE::TESObjectARMO* a_armo) {
        // marth 2026-10-20: the vanilla type keywords, by editor ID (the HasKeywordString idiom MEOBridge
        // uses on ARMO), so a mod's helmet that carries them counts and a circlet / wig / hair accessory
        // (none of them carries either) does not.
        return a_armo && (a_armo->HasKeywordString("ArmorHelmet") || a_armo->HasKeywordString("ClothingHead"));
    }

    bool WearsHelmets(const FollowerState* a_state) {
        if (a_state && a_state->helmetOverride == 1) return true;
        if (a_state && a_state->helmetOverride == 2) return false;
        return Config::g_wearHelmets.load();
    }

    bool MageApparelBuyKey(RE::TESObjectARMO* a_armo, std::uint8_t a_top2Mask,
                           bool a_schoolPrimary, bool a_allowVillain,
                           int& out_tier, std::int32_t& out_metric) {
        out_tier = 0; out_metric = 0;
        if (!a_armo) return false;
        if (IsBlacklistedApparel(a_armo)) return false;   // never rank blacklisted apparel as wearable
        if (a_armo->GetArmorRating() > 0.0f) return false;   // rated armor is kArmor -- clothing/jewelry are rating 0
        if (!a_allowVillain && IsVillainCodedApparel(a_armo)) return false;   // no evil regalia unless the follower is a necromancer
        const std::int32_t value = std::max<std::int32_t>(a_armo->GetGoldValue(), 0);

        // VALUE-PRIMARY (bMageApparelStrictSchool OFF, the default; marth 2026-10-01): pure gold value, one flat tier.
        if (!a_schoolPrimary) { out_tier = 0; out_metric = value; return true; }

        // SCHOOL-PRIMARY (bMageApparelStrictSchool ON only): tier 2 = fortifies a top-2 school
        // (ranked by score then fanciness within), tier 1 = plain (no school fortify),
        // tier 0 = off-school enchant. So a cheap school robe beats a pricey wrong-
        // school one, and a bare slot still fills with plain clothing.
        static constexpr RE::ActorValue kBySchoolBit[5] = {
            RE::ActorValue::kAlteration, RE::ActorValue::kConjuration,
            RE::ActorValue::kDestruction, RE::ActorValue::kIllusion,
            RE::ActorValue::kRestoration,
        };
        bool matched = false; int bestScore = 0; float bestMag = 0.0f;
        for (int bit = 0; bit < 5; ++bit) {
            if (!((a_top2Mask >> bit) & 1)) continue;
            float mag = 0.0f;
            const int sc = SchoolMatchScore(a_armo, kBySchoolBit[bit], &mag);
            if (sc > 0 && (!matched || sc > bestScore || (sc == bestScore && mag > bestMag))) {
                matched = true; bestScore = sc; bestMag = mag;
            }
        }
        if (matched) {
            out_tier = 2;
            out_metric = value + static_cast<std::int32_t>(bestMag);
            return true;
        }
        out_tier   = (ApparelFortifiedSchool(a_armo) == RE::ActorValue::kNone) ? 1 : 0;  // plain > off-school
        out_metric = value;
        return true;
    }

    // ── THE SALE PATH'S KEEP GATES (86e3t212u review F2: shared with logistics/Storage.cpp) ─────────────────────────────────
    // Moved VERBATIM out of EconomyProbeImpl's sell loop (they were per-item expressions over per-follower inputs), so the off-class
    // storage's retrieval asks the very same question the sell loop asks: "would this unworn piece be kept?".
    SaleKeepGates BuildSaleKeepGates(RE::Actor* a_follower, const FollowerState& a_state) {
        SaleKeepGates g;
        g.equipWeaponOn = APMFBridge::EquipWeaponEnabled();
        g.equipArmorOn  = APMFBridge::EquipArmorEnabled();
        if (!g.equipWeaponOn)
            for (int hand = 0; hand < 2; ++hand)
                if (auto* eq = a_follower->GetEquippedObject(hand == 1)) g.heldWeap[hand] = eq->As<RE::TESObjectWEAP>();
        g.wantsRangedGambit = TableHasAction(a_state.combat(), Vocab::kActEquipRanged);
        const bool wantsMeleeGambit  = TableHasAction(a_state.combat(), Vocab::kActEquipMelee);
        const std::uint8_t effPickB24 = EffectiveClassPick(a_follower->GetFormID(), a_state);
        g.mageModeB24 = IsCasterFollower(a_state) &&
            (effPickB24 == 3 || (effPickB24 == 0 && !wantsMeleeGambit && !g.wantsRangedGambit));
        g.wearsHelmets = WearsHelmets(&a_state);
        return g;
    }

    // OFF-ROLE LAUNCHER (marth 2026-10-18: "off-role weapons go to SELL"): a bow / crossbow outside the ranged role or the ammo family.
    bool OffRoleLauncher(const SaleKeepGates& a_g, const WeaponRoles& a_roles, const RE::TESObjectWEAP* a_weap) {
        return a_weap && WeaponClassOf(a_weap->GetWeaponType()) == WepClass::Ranged &&
            (!a_roles.doRanged || (a_g.mageModeB24 && !a_g.wantsRangedGambit) ||
             !RangedInFamily(a_weap, a_roles.wantCrossbow));
    }

    // Harbinger EquipWeapon = 0 for MFO: an unworn weapon of the SAME class as one he is holding is an upgrade he can never put on.
    bool WeapCannotEquip(const SaleKeepGates& a_g, RE::TESObjectWEAP* a_weap, bool a_unworn) {
        if (!a_weap || a_g.equipWeaponOn || !a_unworn) return false;
        for (auto* hw : a_g.heldWeap)
            if (hw && hw != a_weap && WeaponClassOf(hw->GetWeaponType()) == WeaponClassOf(a_weap->GetWeaponType()))
                return true;
        return false;
    }

    // Harbinger EquipArmor (EquipWeapon for a shield) = 0 for MFO: an unworn piece is not kept; a helmet with "Wear helmets" OFF is.
    bool ArmoCannotEquip(const SaleKeepGates& a_g, RE::TESObjectARMO* a_armo, bool a_unworn) {
        return a_armo && a_unworn && !(a_armo->IsShield() ? a_g.equipWeaponOn : a_g.equipArmorOn) &&
               !(IsHelmetPiece(a_armo) && !a_g.wearsHelmets);
    }

    // The sell loop's KEEP verdict for an UNWORN weapon / armor piece that is not a player pick, stock gear, relic or force-sell row:
    // kept by the keep set and not bypassed by an off-role launcher or a Harbinger equip facet at 0. (A blacklisted apparel piece is a
    // force-sell row: never kept.)
    bool SaleKeepsUnworn(const KeepSet& a_keep, const SaleKeepGates& a_g, RE::TESBoundObject* a_obj) {
        if (!a_obj) return false;
        if (auto* w = a_obj->As<RE::TESObjectWEAP>())
            return a_keep.weapons.count(a_obj) && !OffRoleLauncher(a_g, a_keep.roles, w) && !WeapCannotEquip(a_g, w, true);
        if (auto* a = a_obj->As<RE::TESObjectARMO>())
            return !IsBlacklistedApparel(a) && a_keep.armor.count(a_obj) && !ArmoCannotEquip(a_g, a, true);
        return false;
    }
}
