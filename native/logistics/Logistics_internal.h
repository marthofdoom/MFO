#pragma once
// Logistics_internal.h -- the Logistics family's SHARED substrate. One TU
// (Logistics.cpp) used to hold all of this in a single anonymous namespace;
// the mechanical module split (Logistics.cpp / _Cast / _Economy / _Loot)
// moved the cross-module state, types, and small helpers here as `inline`
// (ONE shared instance across the four TUs -- never per-TU copies), and
// declares the big cross-module helpers next to the module that defines
// them. Single-module helpers stay file-local in their module. NOT a public
// API: only the four Logistics*.cpp TUs may include this.

#include "PCH.h"
#include "iaus/EffectMirror.h"       // INVARIANTS #84: active-effect reads through the main-built mirror
#include "Logistics.h"
#include "Evaluator.h"
#include "Vocabulary.h"
#include "Scheduler.h"   // LootPartyInCombat: Scheduler::PartyCombat
#include "iaus/LootNeed.h"   // LootTuning: the guard / gate / batch-hold rows the loot code reads
#include "Config.h"
#include "cast/Actuation.h"   // cast-in-logistics: reuse the combat cast path (Fire)
#include "CasterConsent.h"  // ClassifySpell: beneficial-vs-hostile OOC cast routing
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
#include "Progression.h"  // perk STYLE votes (TallyStyleVotes) -- weapon/armor style by perks
#include "TheftGate.h"    // the universal theft gate: every take road (ClickUp 1dfcuabczbg)
#include "InvSnapshot.h"  // INVARIANTS #84: the worker reads inventories through InvSnap, never a live engine list
#include "Steal.h"        // batch L: the witness pre-check shared by act.steal (G13) and owned locks (G14)
#include "MEOBridge.h"    // MEO gem transfer on gear swap (#17) + WornUid
#include "Papyrus.h"      // route 2b acquire probe: VM-dispatched ObjectReference.Activate
#include "MainThread.h"   // the pump (§0.37): live-vendor reads MUST run on the main thread
#include "Sightline.h"    // LoS + line-of-fire gate on the OOC hostile-FF direct fallback
#include "Followers.h"    // #62 on-load beast-head sweep iterates g_active (main thread)
#include <functional>     // #62 self-reposting on-load sweep closure
#include <memory>         // std::shared_ptr for that closure
#include "TradeBridge.h"  // #21 econ bridge: MFO_Trade Papyrus round-trip (Phase 0 self-test)
#include <mutex>          // T#69: g_stockMx -- g_stockGear is a real cross-thread map (worker + co-save)

// <windows.h> is BANNED outside Board.cpp (it #defines GetObject and hijacks
// BGSDefaultObjectManager::GetObject<T>) -- so declare the one Win32 call we
// need by hand, exactly as Targeting.cpp does. Used only for QuickLoot presence.
extern "C" __declspec(dllimport) void* __stdcall GetModuleHandleA(const char* a_name);

namespace MFO::Logistics {

        // Apparel MFO must NEVER wear or keep, even when it ranks well -- marth's annoyance
        // list (e.g. a light-emitting circlet). Blacklisted pieces are force-sold like a
        // redundant inferior. Case-sensitive name-contains; extend kApparelBlacklist as needed.
        inline bool IsBlacklistedApparel(RE::TESObjectARMO* a_armo) {
            if (!a_armo) return false;
            const char* nm = a_armo->GetName();
            if (!nm || !*nm) return false;
            static constexpr const char* kApparelBlacklist[] = { "Circlet of Light" };
            const std::string_view name = nm;
            for (const char* b : kApparelBlacklist)
                if (name.find(b) != std::string_view::npos) return true;
            return false;
        }

        // ── tuning that is NOT surfaced as config ───────────────────────────
        // The three MCM keys are fFirstDibsDelay / fQuickLootWaiver / bLogistics
        // (the M6 contract). These two are structural, not preferences, so they
        // stay compile-time.

        // §4.8: the idle tick is ~1 s (DESIGN §4.1's out-of-combat rate), NOT the
        // 133 ms combat deadline -- nothing here is reflex-timed, and an
        // inventory walk per tick is only affordable at this cadence.
        constexpr auto kLogisticsInterval = std::chrono::milliseconds(1000);

        // The "consideration radius" (§4.8.3) is now Config::g_lootRadius, tunable
        // by editing the synced INI (fLootRadius) with no rebuild. Until active
        // pathing lands (deferred "Option A"), this is a TELEPORT-GRAB radius --
        // the follower takes from any eligible corpse/container within it without
        // walking there. Arm's-reach (200u) proved too small on the deck: a corpse
        // is rarely that close once a fight ends, so looting looked dead (marth,
        // 2026-07-29). The parent-cell walk (§0.30) still iterates only the
        // follower's own cell, so a radius past one cell (~4096u) gains nothing.

        // The loot LRUs are bounded and deliberately NOT serialized (#22h):
        // worst case after a load is one more first-dibs wait on an
        // already-picked corpse, which is not worth a growing co-save record.
        constexpr size_t kLruCap = 256;

        using Clock = std::chrono::steady_clock;

        // ── transient, main-thread-only, cleared on revert ──────────────────
        // Same discipline as Loadout's g_debt: no lock, no cross-thread reader,
        // reconstructed from live state rather than persisted.

        // When each follower may next take a logistics action. The ~1 s cadence
        // gate; also the natural one-action-per-tick rate limit (§4.8.3).
        inline std::unordered_map<RE::FormID, Clock::time_point> g_nextTick;
        // THE LANDING RETRY (INVARIANTS #83): a corpse visit the TheftGate landing hold refused (a take of the same form type is still
        // queued to the main thread, which lands one frame later) is re-entered after kLandingRetry, not after the full cadence, so the
        // "take everything in ONE visit" strip is not stretched by a second per retry. A guard-pending refusal keeps the full cadence.
        constexpr auto kLandingRetry = std::chrono::milliseconds(150);
        inline void RearmForLanding(RE::FormID a_id, Clock::time_point a_now) { g_nextTick[a_id] = a_now + kLandingRetry; }

        // The player handles an inventory (container / gift / barter menu): the vanilla menus build their lists from the containers MFO
        // would be mutating, so no transfer runs under one. Main-thread read (UI::IsMenuOpen; the logistics worker uses it too, LootScan).
        // Shared by Storage (no confirm reads a count, no new move) and TheftGate's queued corpse transfers (wait for the next frame).
        inline bool InventoryMenuOpen() {
            auto* ui = RE::UI::GetSingleton();
            return ui && (ui->IsMenuOpen(RE::ContainerMenu::MENU_NAME) || ui->IsMenuOpen(RE::GiftMenu::MENU_NAME) ||
                          ui->IsMenuOpen(RE::BarterMenu::MENU_NAME));
        }

        // POST-BATTLE SHED GATE. The last steady_clock instant each follower was
        // OBSERVED in a fight, stamped by NoteInCombat (below) from the Scheduler's
        // PARTY-combat branch on every party-combat service, own IsInCombat() or
        // not (fix/mfo-party-combat-gate, 2026-09-21). This service path is
        // entered out of party combat, and ALSO for an own-OOC follower inside a
        // party fight when the combat table took no action (Scheduler.cpp's
        // serviceOwnOoc). ShedOffRoleWeapon requires kShedPostBattleDwell to have
        // elapsed since that stamp before it drops anything, so a mid-fight
        // IsInCombat() FLAP (a brief LoS loss / disengage that the Scheduler
        // services the follower straight through) can never mature the dwell, and
        // neither can an own-OOC stretch inside a party fight: the next
        // party-combat service re-stamps `now` and resets the clock. Worker-only,
        // no lock -- both the stamp and the read run on the same BSJobs worker tick,
        // sequential across followers (#4). Save-scoped: cleared on revert.
        inline std::unordered_map<RE::FormID, Clock::time_point> g_lastCombatSeen;

        // The shed's last-logged FISTS verdict per follower (marth's rule: fists
        // are never a valid fighting style unless the Progression add-on is
        // installed AND unarmed perks were allocated through it). Packed
        // (valid | progression<<1 | unarmedVotes<<2) so the `[shed] ... fists`
        // line is written once per CHANGE, not once per idle tick -- a follower
        // carrying one off-role weapon is evaluated every tick forever.
        // Worker-only, no lock (#4); save-scoped, cleared with the dwell map.
        inline std::unordered_map<RE::FormID, std::uint32_t> g_shedFistsLogged;

        // How long a follower must be CONTINUOUSLY out of combat before the shed
        // will drop an off-role weapon -- long enough that a combat LULL (LoS loss,
        // a target dying, a disengage) can't be mistaken for "the battle is over".
        // A vanilla combat lull is sub-second to ~2 s; 3 s clears it with margin.
        constexpr auto kShedPostBattleDwell = std::chrono::seconds(3);

        // The last source the PLAYER took from (Claim-and-Release R1). When their
        // next take is from a DIFFERENT source, the previous one's claim RELEASES
        // -- they took what they wanted there and left the rest. Set by the sink.
        inline RE::FormID g_lastLootSource = 0;

        // Per-follower per-AV drink cooldown (M5): a duration restore potion
        // must not be chain-drunk while its effect is still active. Key is
        // (follower FormID << 8 | av-index).
        inline std::unordered_map<std::uint64_t, Clock::time_point> g_drinkUntil;

        // Per-(follower,SPELL) OOC cast pacing window. Namespace scope (not a
        // function-local static) so ClearTransientState wipes it on revert -- an
        // FF-dynamic follower ID gets reused, and a stale window would MUTE an OOC
        // cast rule in the next save; unbounded, it would also grow across saves.
        // Key composed like g_drinkUntil ((follower << 32) | spell).
        inline std::unordered_map<std::uint64_t, Clock::time_point> g_logiCastUntil;

        // (The OOC heal-effect predicate that classified a streamable concentration
        // heal was removed with the `healStream` stopgap -- concentration now
        // delivers through Actuation::CastTargetDirect, which classifies via
        // CasterConsent::ClassifySpell. See the cast dispatch below.)

        // Refs the PLAYER has taken from -- the waiver (#22h). Presence collapses
        // the delay to fQuickLootWaiver, and the timestamp RESETS on every take
        // so the follower moves in that many seconds after the player's LAST
        // take, not their first (the QuickLoot-IE case). Bounded LRU.
        inline std::unordered_map<RE::FormID, Clock::time_point> g_playerLooted;

        // COIN-PURSE ROAD LATCH (86e3f9pkg closing round, carve-out b): set on the FIRST real
        // proof that an NPC harvest does not credit the follower (the readback saw the purse
        // HARVESTED and his coin did not rise). From then on IsCoinPurseFlora admits nothing
        // for the rest of the process -- a loud refusal ([error] line), never a silent walk-
        // harvest-nothing loop. Worker only (the scan and the readback run on it).
        inline bool g_coinFloraLatched = false;

        // Evict the oldest entry when a bounded map is over cap. n <= kLruCap and
        // inserts are rare, so the O(n) scan is cheaper than carrying a deque.
        inline void EvictOldest(std::unordered_map<RE::FormID, Clock::time_point>& a_map) {
            if (a_map.size() <= kLruCap) return;
            auto oldest = a_map.begin();
            for (auto it = a_map.begin(); it != a_map.end(); ++it) {
                if (it->second < oldest->second) oldest = it;
            }
            a_map.erase(oldest);
        }

        inline RE::FormID PlayerID() {
            auto* p = RE::PlayerCharacter::GetSingleton();
            return p ? p->GetFormID() : 0x14;   // 0x14 is the fixed player FormID
        }

        // (Loot eligibility is now Claim-and-Release -- see g_claim / ClaimRejected
        // / the tier gate in LootNearby. The old flat-delay LootEligible is gone.)

        // ── the follower's equipped ranged weapon, for ammo matching ────────
        // Returns the equipped bow/crossbow, or nullptr. Reads the NAMED
        // follower only (#14).
        // Is this ammo a bolt? The CATALOG decides (read from the real record by
        // the patcher) -- runtime TESAmmo::IsBolt() proved unreliable: vanilla
        // Iron/Steel/Ancient Nord arrows report IsBolt()==true here, so the arrow
        // gambit rejected every arrow on a corpse (deck arrowprobe, 000C5684).
        // Uncatalogued ammo falls back to the kNonBolt flag read through
        // GetRuntimeData() (mod still runs with no patcher) -- never IsBolt(), whose
        // fork body reads the wrong layout offset (field 2026-09-26).
        // AmmoIsBolt is defined in the PUBLIC namespace (declared in Logistics.h) so
        // the economy buy side shares it; anon-namespace callers resolve it there.

        // The "low power" cutoff derived from the load order at kDataLoaded: the
        // floor of the SECOND magnitude tier of restore potions, so the weakest
        // tier reads as low power. 0 until computed / when the list has < 2 tiers.
        // ComputeWeakPotionFloor() fills it; LootPotions uses it when iMinPotionMag
        // is 0 (auto). Written once before any loot tick, then read-only.
        inline float g_autoPotionFloor = 0.0f;

        // ── skill-aware weapon selection ────────────────────────────────────
        // marth: "loot equipment based on the follower's combat skills." A weapon
        // upgrade is judged WITHIN the follower's DOMINANT weapon-skill class, and
        // a better in-class weapon beats an out-of-class one they merely happen to
        // hold -- so a two-hander specialist stuck with a dagger will take a
        // greatsword. Classified by the follower's OWN skills and the weapon's
        // type, never by name (§4.8.2). (Armor has its own judge, ArmorScore
        // below: rating x the heavy/light class bias x the perk bias.)
        enum class WepClass : std::uint8_t { OneHand, TwoHand, Ranged, Other };

        inline WepClass WeaponClassOf(RE::WEAPON_TYPE a_t) {
            switch (a_t) {
            case RE::WEAPON_TYPE::kTwoHandSword:
            case RE::WEAPON_TYPE::kTwoHandAxe:      return WepClass::TwoHand;
            case RE::WEAPON_TYPE::kBow:
            case RE::WEAPON_TYPE::kCrossbow:        return WepClass::Ranged;
            case RE::WEAPON_TYPE::kStaff:
            case RE::WEAPON_TYPE::kHandToHandMelee: return WepClass::Other;
            default:                                return WepClass::OneHand;  // 1h sword/dagger/axe/mace
            }
        }

        // Retained for reference / possible reuse; loot no longer skill-forces a
        // weapon role (#weapon-switch), so this is not currently called.
        [[maybe_unused]] inline WepClass BestWeaponClass(RE::Actor* a_f) {
            auto* avo = a_f->AsActorValueOwner();
            if (!avo) return WepClass::OneHand;
            const float one = avo->GetActorValue(RE::ActorValue::kOneHanded);
            const float two = avo->GetActorValue(RE::ActorValue::kTwoHanded);
            const float arc = avo->GetActorValue(RE::ActorValue::kArchery);
            if (two >= one && two >= arc) return WepClass::TwoHand;
            if (arc >= one && arc >= two) return WepClass::Ranged;
            return WepClass::OneHand;
        }

        // The follower currently being serviced this tick, set at ServiceFollower
        // entry. Loot code deep in the call tree (LootEquipment) reads the gambit
        // table through it without threading a_state through every signature --
        // safe because the worker services followers SEQUENTIALLY (one
        // ServiceFollower at a time), so it points at the right state for the
        // whole of that follower's loot pass. Never dereferenced outside it.
        inline const FollowerState* g_svc = nullptr;
        // Bumped once per ServiceFollower call: the key the IAUS loot inventory cache (logistics/LootNeed.cpp) is valid for. Worker only.
        inline std::uint64_t g_svcSeq = 0;

        // Does this table author the given action anywhere? (e.g. an equip-ranged
        // gambit => the follower is meant to use a bow/crossbow, so loot one.)
        inline bool TableHasAction(const std::vector<Gambit>& a_tab, const char* a_op) {
            for (const auto& g : a_tab)
                if (g.enabled && g.actionOpcode == a_op) return true;   // a toggled-OFF rule doesn't count (Fable)
            return false;
        }

        // ── T#69: the STABLE weapon-role signal ──────────────────────────────
        // LootEquipment (what to loot/keep) and ShedOffRoleWeapon (what to hand
        // back) used to each infer "melee" / "ranged" from whatever weapon was
        // MOMENTARILY WIELDED -- but loot and shed run at DIFFERENT times, so
        // each call caught whatever happened to be drawn at THAT instant. A
        // hybrid 1h/bow follower's role flipped between calls (his 1h got shed
        // while the bow was drawn), and a custom follower's own signature
        // weapon -- drawn only sometimes -- read as "off-role" mid-fight and
        // got handed to the player (Feris's Gauldurbow, marth's field report).
        // The fix: judge the role from what the follower actually MAINTAINS --
        // a gambit first, else whatever they physically CARRY -- never what's
        // in hand right now. WHAT gets force-EQUIPPED over a drawn weapon is a
        // wholly separate decision (LootEquipment's equipIt gate, untouched);
        // this only decides what's looted, kept, or shed.
        struct WeaponRoles {
            WepClass melee        = WepClass::Other;   // Other = no melee role at all
            bool     doRanged     = false;
            bool     wantCrossbow = false;              // meaningful only when doRanged
            // ── STYLE BY PERKS (marth 2026-09-13) ─────────────────────────
            // Within the melee class above, the weapon KIND(s) the follower's
            // owned perks are most conditioned on (Progression::WeaponKind
            // bits: sword/dagger/war axe/mace inside OneHand, greatsword/
            // battleaxe/warhammer inside TwoHand). 0 = no preference: no
            // votes, or every kind tied — the default case, byte-identical
            // to the pre-style behaviour. A tie BETWEEN leading kinds keeps
            // them all preferred. Consumed by WeaponScore below.
            std::uint16_t preferKinds = 0;
            // Off-hand style the perks vote for: 0 none/tie, 1 shield
            // (shield-conditioned ranks lead), 2 dual wield (left-hand-
            // weapon-conditioned ranks lead). DETECTED AND LOGGED ONLY today:
            // the engine dual-wields an NPC only under a CombatStyle that
            // allows it (MFO_MeleeStyle does not) and the combat equip lives
            // in Actuation -- both outside this change (see MAP.md).
            std::uint8_t  offHand = 0;
            // ── WHAT HIS PERKS DO TO EACH WEAPON KIND'S DAMAGE (ClickUp 1dfcuabd2pk, marth 2026-11-12) ──
            // By Progression::WeaponKind bit index: 1 + Tuning::perkWeaponWeight x (the engine's ModAttackDamage multiplier for the kind - 1),
            // from the perk-effect table (iaus/PerkEffects.h WeaponFactors; ComputeWeaponRoles fills it). 1.0 everywhere = no table yet, no
            // perk on any kind, or the weight is 0: WeaponScore is then exactly what it was. Consumed by WeaponScore below.
            std::array<float, 9> perkKind{ 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };
        };

        // "Strongly prefers": the multiplier a perk-preferred weapon kind
        // earns in every damage comparison the loot / keep / buy judges run
        // (a bias, never a filter -- a follower with greatsword perks and only
        // a warhammer still fights with the warhammer). 1.5 = a steel
        // greatsword (17) out-scores an ebony warhammer (25); an iron
        // greatsword (15 -> 22.5) does not. Big enough that same-tier loot
        // always follows the perks, small enough that a tier-up still wins.
        constexpr float kStyleBias = 1.5f;

        // Which Progression::WeaponKind a weapon IS -- by the engine's own
        // WeapType keyword on the record (the same vocabulary the perk
        // conditions name), with the WEAPON_TYPE enum as the fallback for a
        // record that lost its keyword. Battleaxe vs warhammer are the same
        // WEAPON_TYPE (kTwoHandAxe) and are told apart ONLY by keyword.
        inline std::uint16_t WeaponKindOf(const RE::TESObjectWEAP* a_w) {
            if (!a_w) return 0;
            using WK = Progression::WeaponKind;
            if (a_w->HasKeywordString("WeapTypeSword"))      return WK::kWkSword;
            if (a_w->HasKeywordString("WeapTypeDagger"))     return WK::kWkDagger;
            if (a_w->HasKeywordString("WeapTypeWarAxe"))     return WK::kWkWarAxe;
            if (a_w->HasKeywordString("WeapTypeMace"))       return WK::kWkMace;
            if (a_w->HasKeywordString("WeapTypeGreatsword")) return WK::kWkGreatsword;
            if (a_w->HasKeywordString("WeapTypeBattleaxe"))  return WK::kWkBattleaxe;
            if (a_w->HasKeywordString("WeapTypeWarhammer"))  return WK::kWkWarhammer;
            // RANGED (2026-10-01, marth: skills pick the type, perks decide how it is used): ranged
            // weapons are classed by the record's ANIMATION TYPE, with the keyword as the other road,
            // so a keyword perk (which names both kinds) biases a keywordless bow or crossbow too.
            // A crossbow-animation weapon is the crossbow kind; any other ranged weapon carrying the
            // WeapTypeBow keyword is the bow kind (vanilla crossbows carry the keyword too, which is
            // why the animation is tested first). Perks are matched to the kind they test for.
            if (a_w->GetWeaponType() == RE::WEAPON_TYPE::kCrossbow) return WK::kWkCrossbow;
            if (a_w->GetWeaponType() == RE::WEAPON_TYPE::kBow ||
                a_w->HasKeywordString("WeapTypeBow"))        return WK::kWkBow;
            switch (a_w->GetWeaponType()) {
            case RE::WEAPON_TYPE::kOneHandSword:  return WK::kWkSword;
            case RE::WEAPON_TYPE::kOneHandDagger: return WK::kWkDagger;
            case RE::WEAPON_TYPE::kOneHandAxe:    return WK::kWkWarAxe;
            case RE::WEAPON_TYPE::kOneHandMace:   return WK::kWkMace;
            case RE::WEAPON_TYPE::kTwoHandSword:  return WK::kWkGreatsword;
            default:                              return 0;   // 2H axe w/o keyword, staff, fists
            }
        }

        // THE in-role melee weapon score every judge compares: base attack
        // damage, times kStyleBias when the weapon is a perk-preferred kind.
        // With no preference (roles.preferKinds == 0) this is exactly the
        // integer attack damage widened to float -- every comparison that
        // used to be `dmgA > dmgB` on uint16 is unchanged in that case.
        inline float WeaponScore(const WeaponRoles& a_roles, const RE::TESObjectWEAP* a_w) {
            if (!a_w) return 0.0f;
            float s = static_cast<float>(a_w->GetAttackDamage());
            const std::uint16_t kind = WeaponKindOf(a_w);
            if (a_roles.preferKinds != 0 && (kind & a_roles.preferKinds) != 0)
                s *= kStyleBias;
            // 1dfcuabd2pk: the engine's own answer for what his perks do to this kind's damage (1.0 = none known: unchanged).
            for (std::size_t i = 0; i < a_roles.perkKind.size(); ++i)
                if (kind & (1u << i)) { s *= a_roles.perkKind[i]; break; }
            return s;
        }

        // ── RANGED PICK: PERK BIAS + AMMO TERM (marth 2026-09-14, built 2026-10-01) ─────────
        // "ranged pick = perk bias + ammo term (no ammo -> below any that has ammo; below nothing
        // only if none has ammo); kinds + ammo matching DATA-DRIVEN from the WEAP record".
        // A Skyrim WEAP record has NO bound-ammo field (TESObjectWEAP carries none; fork header
        // verified): the engine pairs ammo with a weapon by its ANIMATION TYPE -- crossbow
        // animation fires bolt-flagged ammo (AMMO_DATA kNonBolt clear), every other ranged
        // animation fires non-bolt ammo. A modded gun is therefore matched by its own record
        // data, with no per-weapon or bow/crossbow list.
        inline bool RangedUsesBolts(const RE::TESObjectWEAP* a_w) {
            return a_w && a_w->GetWeaponType() == RE::WEAPON_TYPE::kCrossbow;
        }
        // A ranged weapon belongs to the family `a_wantBolt` names: ranged by the record's animation
        // class, family by the ammo it fires. Replaces the old `type == kBow / kCrossbow` pair.
        inline bool RangedInFamily(const RE::TESObjectWEAP* a_w, bool a_wantBolt) {
            return a_w && WeaponClassOf(a_w->GetWeaponType()) == WepClass::Ranged &&
                   RangedUsesBolts(a_w) == a_wantBolt;
        }
        // Rounds the follower carries per ammo family (Logistics::AmmoIsBolt decides the family).
        struct AmmoOwned {
            int arrows = 0, bolts = 0;
            int For(const RE::TESObjectWEAP* a_w) const { return RangedUsesBolts(a_w) ? bolts : arrows; }
        };
        // A weapon with any matching ammo outranks every one without, by a tier no damage reaches
        // (WeaponScore tops out far below it); inside a tier the perk-biased WeaponScore decides.
        // When NO candidate has ammo every candidate sits in the lower tier, so the perk-biased
        // order stands untouched.
        constexpr float kRangedAmmoTier = 1.0e6f;
        inline float RangedPickScore(const WeaponRoles& a_roles, const RE::TESObjectWEAP* a_w,
                                     const AmmoOwned& a_ammo) {
            return WeaponScore(a_roles, a_w) + (a_ammo.For(a_w) > 0 ? kRangedAmmoTier : 0.0f);
        }

        // ── ARMOR CLASS BY SKILL + PERKS (marth 2026-09-14) ─────────────────
        // "Highest skill wins the category, most-perked style within a
        // category wins; strong bias, not exclusion; no assumption of Adamant
        // or any overhaul." FIELD (Deck log on 69c5b3c, Fable): after a respec
        // Adelinda (Heavy 15 / Light 69) and Cicero (Heavy 20 / Light 77) kept
        // wearing heavy armor and Cicero BOUGHT more (Falkreath Helmet, rating
        // 18, over light 13s), because every rated-armor compare MFO ran was
        // raw rating vs raw rating with NO class term, and the ENGINE's auto-
        // equip (highest rating per slot, skill-blind) was the actual wearer --
        // MFO never un-wore anything. The old ArmorClassSuits (since deleted,
        // MFO-B17) was the only skill read and a candidate-side FILTER; the
        // votes were consumed only on a tie.
        // THE judge is now ArmorScore (logistics/Gear.cpp)
        // = rating x classBias x perkBias -- the armor twin of
        // WeaponScore / kStyleBias above -- and EVERY rated-armor compare runs
        // on it: ArmorIsBetter, CarriesSlotArmorAtLeast, LootEquipment's best-
        // first pick, EquipBestOwnedGear's owned-upgrade pick (which is what
        // displaces a worn heavy cuirass with an owned light one), the economy
        // keep buckets, the redundant-inferior force-sell (the trade's
        // RemoveItem is the proven un-wear), BuildBuyThresholds' per-slot
        // baseline and TradeBridge::PlanBuy (TradeBridge::ArmorScoreOf, the
        // same arithmetic). They share ONE score by design: bias one site alone
        // and loot and keep disagree, so a looted piece sells or a bought one
        // is never worn.
        //
        // kArmorClassBias -- the multiplier a piece of the follower's OWN class
        // (the higher BASE armor skill) earns. 2.0, so a same-tier in-class
        // piece always beats the off-class one (vanilla cuirasses):
        //   light specialist: hide 20x2=40 > iron 25; leather 26x2=52 > steel 31;
        //                     elven 29x2=58 > dwarven 34; glass 38x2=76 > ebony 43
        //   heavy specialist: iron 25x2=50 > leather 26; steel 31x2=62 > glass 38
        //                     (every heavy cuirass x2 beats every light one)
        // It is a BIAS, never a filter: a light specialist in hide (20x2=40)
        // still takes a found ebony plate (43) -- a real tier-up wins; a bare
        // slot takes any off-class piece over nothing; clothing (rating 0)
        // scores 0 and rides through untouched, as does creature armor (the
        // IsCreatureArmor filters are upstream of every score).
        constexpr float kArmorClassBias = 2.0f;
        // kArmorPerkBias -- the extra step for the class the follower's OWNED
        // perk ranks are conditioned on (StyleVotes::armor[0] heavy vs [1]
        // light, the leading vote; a tie is no vote). The kStyleBias shape,
        // smaller: it only re-orders pieces when skills and perks disagree, and
        // 1.25 < 2.0 so the skill still wins the category (a heavy-skilled
        // follower with light perks scores heavy x2.0 vs light x1.25).
        constexpr float kArmorPerkBias = 1.25f;

        // A follower's armor preference: the two multipliers ArmorScoreOf
        // applies, plus the inputs (diagnostics for the [armor] line). Computed
        // by ArmorPrefFor (logistics/Gear.cpp) from BASE skills
        // (GetBaseActorValue -- the same read as ProgAllocator's
        // DominantArmorSkill) and the perk-vote MIRROR (StyleVotesFor, never
        // TallyStyleVotes off-main). The wardrobe and the allocator agree on the
        // base-skill read but NOT on an exact skill tie: the wardrobe breaks it by
        // the perk votes (light when those tie too), DominantArmorSkill goes
        // straight to light (MFO-B17 b).
        // Compute it ONCE per scan and hand it to the pref-taking overloads
        // below; the Actor* overloads recompute it per call (AV reads + the
        // mirror lock) and are for single-candidate sites.
        struct ArmorPref {
            float heavyBias  = 1.0f;
            float lightBias  = 1.0f;
            bool  heavyClass = false;   // the winning category (false = light, the tie default)
            float heavySkill = 0.0f;    // base Heavy Armor
            float lightSkill = 0.0f;    // base Light Armor
            int   heavyVotes = 0;       // StyleVotes::armor[0]
            int   lightVotes = 0;       // StyleVotes::armor[1]
            // 1dfcuabd2pk: the perk-effect factors ALREADY multiplied into the two biases (iaus/PerkEffects.h ArmorFactor: 1 + weight x (the
            // engine's ModArmorRating multiplier for the type - 1)). Kept for the [armor] line; 1.0 = none known.
            float heavyPerk  = 1.0f;
            float lightPerk  = 1.0f;
        };

        // THE rated-armor score: rating x the follower's multiplier for the
        // piece's ArmorType (heavy / light; anything else -- clothing, a modded
        // rated "clothing" -- is the raw rating). Rating <= 0 scores 0 exactly
        // (clothing / jewelry never compete here; the callers' rating>0 gates
        // stay). The arithmetic is TradeBridge::ArmorScoreOf so the buy planner
        // (which has no Actor on the VM thread, only the worker-built
        // thresholds) ranks a light-vs-heavy piece exactly as loot/keep do.
        inline float ArmorScore(const ArmorPref& a_pref, RE::TESObjectARMO* a_armo) {
            if (!a_armo) return 0.0f;
            return TradeBridge::ArmorScoreOf(a_armo->GetArmorRating(), a_armo->GetArmorType(),
                                             a_pref.heavyBias, a_pref.lightBias);
        }

        // ── THE HEAD SLOT is THREE biped bits, not one (field 2026-09-14) ───
        // Vanilla helmets (Imperial Light Helmet 00013EDB, Elven Helmet
        // 0001391D, Leather/Iron Helmet, Shrouded Cowl 000D2842) carry BOD2 =
        // 31 Hair + 42 Circlet with NO bit 30 Head; IA/Dwemer helmets carry
        // 30+31+42+43. A kHead-only test therefore saw every vanilla helmet
        // as "not a head piece": never bought (ArmorBuySlot -1), never a head
        // baseline, never kept, sold as junk, never looted -- and the inverse,
        // a bit-30 helmet judged a worn 31+42 helmet as a BARE head and MFO
        // scored a DOWNGRADE ("OWNED armor 'Dwemer Helmet' [Heavy] 20 <- worn
        // 'Shrouded Cowl' [Light] 32.5"). ONE predicate for "covers the head",
        // the SAME three bits MageClothingSlot / WornInLogicalSlot(0) already
        // use: ArmorBuySlot, the keep buckets, ArmorIsBetter and the [armor]
        // log all route through it. Rating-0 circlets are still excluded by
        // every consumer's own rating<=0 gate; this is slot identity only.
        inline bool IsHeadSlotMask(std::uint32_t a_mask) {
            using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
            constexpr std::uint32_t kHeadBits =
                static_cast<std::uint32_t>(Slot::kHead) |
                static_cast<std::uint32_t>(Slot::kHair) |
                static_cast<std::uint32_t>(Slot::kCirclet);
            return (a_mask & kHeadBits) != 0;
        }

        // ── PERK-STYLE MIRROR (worker reads, main thread writes) ────────────
        // Progression::TallyStyleVotes reads the base's live perk array, which
        // the allocator mutates on the MAIN thread (AddPerk/RemovePerk realloc
        // it) -- so the tally runs on the main thread (MainThread::Post) and
        // the worker reads a per-follower COPY under g_styleMx, the g_stockMx /
        // g_hmsFiredMask mirror pattern. Refresh cadence sized to the change
        // rate: perks change on a board action or a level-up, never per tick,
        // so a 10 s re-tally is prompt and negligible (one perk-array walk per
        // follower per 10 s). First read of a follower returns NO votes (the
        // default, no-bias case) until the posted tally lands next frame.
        // VR (no pump): Post is a no-op -> votes stay empty -> default behaviour.
        // CLEARED ON LOAD: derived from live perks and never persisted, but a
        // stale copy across a load is NOT harmless -- ShedOffRoleWeapon acts on
        // `votes.unarmed` (a DROP), and StyleVotesFor hands back the previous
        // copy while only posting a refresh. So Serialization::ResetAllState
        // calls Logistics::ClearStyleMirror() (Logistics_Loot.cpp) after
        // StopPump() + MainThread::Clear(): that wipes both the stale copy and
        // the `inFlight` latch (a Post discarded by MainThread::Clear() would
        // otherwise leave the latch set for the process lifetime). Fable F1/F4.
        struct StyleMirror {
            Progression::StyleVotes votes;
            Clock::time_point       stamp{};
            bool                    inFlight = false;
            std::uint32_t           loggedRole = 0xFFFFFFFFu;   // last [role] line's {melee, doRanged} (log on change)
            std::uint32_t           loggedPick = 0xFFFFFFFFu;   // last [style] line's pick (log on change)
            std::uint64_t           loggedArmor = 0;             // last [armor] line's {class, worn-set} key (0 = never; log on change)
        };
        inline std::mutex g_styleMx;
        inline std::unordered_map<RE::FormID, StyleMirror> g_styleMirror;
        constexpr auto kStyleRefresh = std::chrono::seconds(10);

        // Equipment-loot judging context: the follower's combat role/mage-mode
        // gate plus the baselines any weapon/armor candidate must beat, all
        // computed ONCE from the follower's OWN gear (BuildEquipmentContext,
        // Logistics_Loot_Equipment.cpp). Shared type: LootEquipment's
        // container scan AND LooseEquipmentQualifies (route 2b, LootNearby in
        // Logistics_Loot.cpp) build/consume it, so a bare sword on the ground
        // is judged by the EXACT same rule as one in a corpse's pack -- ONE
        // decision path, two call sites, two translation units.
        struct EquipmentContext {
            WepClass      meleeTargetClass  = WepClass::Other;
            bool          doRanged          = false;
            bool          wantCrossbow      = false;
            bool          wantBackup        = false;
            bool          daggersOnly       = false;
            bool          useMageApparel    = false;
            std::uint8_t  mageTop2          = 0;
            bool          mageSchoolPrimary = true;
            bool          mageAllowVillain  = false;
            // "WEAR HELMETS" OFF for this follower (ClickUp 86e3phy41; !WearsHelmets): the loot judge
            // never takes a head piece (IsHelmetPiece), container or loose. Read ONLY by the two loot
            // armor branches (LootEquipment / LooseEquipmentQualifies); the keep set ignores it.
            bool          noHelmets         = false;
            // Best in-role MELEE weapon already carried, as a WeaponScore (attack
            // damage x the perk-style bias; == the integer damage when the
            // follower has no preferred kind). Every in-role candidate is
            // compared through the SAME WeaponScore(roles, weapon).
            float         baseScore         = 0.0f;
            // SECOND ONE-HANDER (dual wield by perks, 2026-09-14): wantOffHand =
            // roles.offHand == 2 AND the melee target class is OneHand -- the
            // follower fights with two one-handers, so a second in-class one-
            // hander is loot too. offHandBaseScore = the SECOND-best owned in-
            // class one-hander's WeaponScore (a count >= 2 stack counts twice;
            // 0 when he owns fewer than two): the bar the second must beat,
            // as baseScore is the bar for the first. Mirrored in
            // TradeBridge::BuyThresholds for the buy side and in the economy
            // keep buckets (top-2 kept) so loot, keep and buy agree.
            bool          wantOffHand       = false;
            float         offHandBaseScore  = 0.0f;
            WeaponRoles   roles;                   // the roles the score was built from
            ArmorPref     armorPref;               // the armor class/perk bias every rated-armor compare in this scan uses
            std::uint16_t myRangedDmg       = 0;   // best ranged weapon already carried
            std::uint16_t myBackupDmg       = 0;   // best mage sidearm already carried
            bool          wantsMelee        = false;   // diagnostics only
            bool          wantsRanged       = false;   // diagnostics only
            RE::ActorValue school           = RE::ActorValue::kNone;   // diagnostics only
            int           castGambits       = 0;        // diagnostics only
            // THE SILVER SLOT (ClickUp 86e3p2gp9): an enabled act.equip_silver rule and no silver
            // melee weapon owned (Logistics::WantsSilverWeapon) -> one silver melee weapon is loot,
            // STOCKED (never equipped in place: the gambit puts it in the hand when it is wanted).
            bool          wantSilver        = false;
            bool          silverOneHand     = false;   // ... one-handed only (SilverNeedsOneHand, review F2)
            // SILVER AMMO (marth 2026-10-12): a RANGED follower with an enabled silver rule and no silver
            // ammo of his kind (WantsSilverAmmo) -> up to kSilverAmmoStock rounds are loot (a body's stack).
            bool          wantSilverAmmo    = false;
            bool          silverAmmoBolt    = false;   // ... his kind: bolts (crossbow) vs arrows (bow)
        };

        // ── the looting dispatcher ──────────────────────────────────────────
        // APPEND-ONLY (marth CLAUDE.md hard rule): existing ordinals are
        // frozen, new categories go at the end.
        enum class Category { Arrows, Bolts, Potions, Equipment, Gold, Jewelry, SoulGems, Lockpicks,
                               Ingredients, Valuables,
                               Museum,     // LOTD (logistics/Lotd.cpp) -- Valuables-tier dibs
                               SmithMats,  // TOWN PHASE 2 R8: the smithing want list's materials, whatever his gambits (Errand::Smith); free tier
                               Steal,      // batch L, card G13 (act.steal): LOOSE items only, owned ones included; Steal::Check at arrival and at the write; free tier
                               PickLocks };// batch L, card G14 (act.pick_locks): LOCKED chests only, opened for his ordinary loot rules; owned ones through Steal::Check

        // Category label for the [loot] diagnostic. Naming the scanned category is
        // the ONLY way to read the composition line: "empty=36" is meaningless
        // without knowing whether the follower was hunting arrows (rare on bodies)
        // or gold (common) that tick (marth: "he never loots arrows").
        inline const char* CatName(Category a_cat) {
            switch (a_cat) {
            case Category::Arrows:    return "arrows";
            case Category::Bolts:     return "bolts";
            case Category::Potions:   return "potions";
            case Category::Equipment: return "equipment";
            case Category::Gold:      return "gold";
            case Category::Jewelry:   return "jewelry";
            case Category::SoulGems:  return "soulgems";
            case Category::Lockpicks: return "lockpicks";
            case Category::Ingredients: return "ingredients";
            case Category::Valuables: return "valuables";
            case Category::Museum:    return "museum";
            case Category::SmithMats: return "smithmats";
            case Category::Steal:     return "steal";
            case Category::PickLocks: return "picklocks";
            default:                  return "?";
            }
        }

        // CLUTTER categories are exempt from Config::g_playerBubble (the
        // convergence-yield gate): lockpicks/arrows/bolts are Free-tier
        // consumables nobody else competes for, so a follower should still
        // grab them right under the player's feet instead of deferring like
        // real Valuables/Gear does. Checked at every bubble-gate site in
        // Logistics_Loot.cpp + the arrival site in Logistics.cpp.
        inline bool IsClutterCat(Category a_cat) {
            return a_cat == Category::Lockpicks || a_cat == Category::Arrows ||
                   a_cat == Category::Bolts;
        }

        // LOOT RUN ORDERING (marth, "no-dibs + closest only first, then the dibs
        // items later in the runs, no pauses"). Mirrors TierReleased's own
        // free-tier branch exactly: Arrows/Bolts/Potions/Lockpicks/Ingredients
        // release at once (no dibs, nobody competes). Equipment (short anti-
        // snatch grace) and Gold/Jewelry/SoulGems/Valuables (full dibs chain)
        // are NOT free-tier for this ordering -- they're deferred to the
        // second pass so a follower always sweeps what's immediately available
        // before ever waiting on a dibs-gated category. Ordering only -- does
        // not touch TierReleased's timing.
        inline bool IsFreeTierCat(Category a_cat) {
            return a_cat == Category::Arrows || a_cat == Category::Bolts ||
                   a_cat == Category::Potions || a_cat == Category::Lockpicks ||
                   a_cat == Category::Ingredients || a_cat == Category::SmithMats ||
                   a_cat == Category::Steal || a_cat == Category::PickLocks ||   // batch L: owned things are nobody's dibs; the witness pre-check is their gate
                   a_cat == Category::Museum;   // marth 2026-11-17 (F3): a museum-needed item skips the player-dibs wait
        }

        // Same ordering test at the OPCODE level, for the two gambit-table
        // dispatch loops (Logistics.cpp's per-tick loop + RunExcursionScan)
        // that switch on the raw Vocab op string before ever resolving a
        // Category. Kept in lockstep with IsFreeTierCat/TierReleased.
        inline bool IsDibsTierLootOp(const std::string& a_op) {
            return a_op == Vocab::kActLootEquipment || a_op == Vocab::kActLootGold  ||
                   a_op == Vocab::kActLootJewelry   || a_op == Vocab::kActLootSoulGems ||
                   a_op == Vocab::kActLootValuables;   // Museum is free-tier since 2026-11-17 (F3): pass 0 takes it
        }

        // The Category twin of IsDibsTierLootOp, for the IAUS passes (they walk Categories, not opcodes): the one predicate that decides which
        // categories pass 0 of the loot run ordering defers. Museum is FREE tier since 2026-11-17 (F3), so pass 0 runs it.
        inline bool IsDibsTierCat(Category a_cat) {
            return a_cat == Category::Equipment || a_cat == Category::Gold || a_cat == Category::Jewelry ||
                   a_cat == Category::SoulGems || a_cat == Category::Valuables;
        }

        // Every opcode that names a LOOT action (as opposed to drink/torch/cast,
        // which share the same per-tick fall-through in Logistics.cpp). Used to
        // gate the [L] glyph's real-acquisition stamp (g_justLooted) onto loot
        // opcodes only -- a successful drink/torch/cast must not light "Looting".
        inline bool IsLootOp(const std::string& a_op) {
            return a_op == Vocab::kActLootArrows        || a_op == Vocab::kActLootBolts    ||
                   a_op == Vocab::kActLootPotions        || a_op == Vocab::kActLootHealthPotion ||
                   a_op == Vocab::kActLootStaminaPotion  || a_op == Vocab::kActLootMagickaPotion ||
                   a_op == Vocab::kActLootEquipment      || a_op == Vocab::kActLootGold     ||
                   a_op == Vocab::kActLootJewelry        || a_op == Vocab::kActLootSoulGems ||
                   a_op == Vocab::kActLootLockpicks      || a_op == Vocab::kActLootIngredients ||
                   a_op == Vocab::kActLootValuables      || a_op == Vocab::kActLootMuseum ||
                   a_op == Vocab::kActSteal;   // batch L: the [L] glyph lights on a CONFIRMED steal too (act.pick_locks opens a lock, it takes nothing)
        }

        // IAUS LOOTING (ClickUp 1dfcuabd18f, logistics/LootNeed.cpp): the loot rows IAUS looting REPLACES when it is on for a follower
        // (marth 2026-11-12: "replaced, never stacked"). Museum (LOTD road) and steal (act.steal, a crime-shaped road) keep their rows,
        // and act.pick_locks is not a loot op at all.
        inline bool IsIausNeedLootOp(const std::string& a_op) {
            return IsLootOp(a_op) && a_op != Vocab::kActLootMuseum && a_op != Vocab::kActSteal;
        }

}

// The loot TRAVEL substrate (travel intents and slots, stall / sticky / gate /
// actor-block state, scan timing) lives in its own header, included HERE so
// every declaration keeps its original position.
#include "LootTravel_internal.h"

namespace MFO::Logistics {

        // Per-source CLAIM state (Claim-and-Release). The player holds an implicit
        // claim on a source until evidence RELEASES it; this tracks that evidence.
        // Worker-tick-only, bounded LRU, not serialized (#22h: worst case after a
        // load is one more fair-chance wait). Replaces the old bare g_seen map.
        struct Claim {
            Clock::time_point seen{};        // when the FOLLOWER first saw it (gear grace, abandon)
            Clock::time_point lastAccrue{};  // last tick fair-chance was accrued (dedupe, see below)
            float             nearSecs = 0;  // accrued player near+visible time (fair chance)
            bool              everNear = false;   // player ever within chanceRadius (abandon backstop)
            bool              rejected = false;   // player engaged then moved on (R1: to another source)
            Clock::time_point farSince{};    // player has been beyond departRadius since this (departure release)
        };
        inline std::unordered_map<RE::FormID, Claim> g_claim;
        constexpr float kTickSecs = 1.0f;   // ~kLogisticsInterval, the fair-chance accrual step
        constexpr float kDepartRelease = 3.0f;   // player near then gone this long -> release Valuables (P3)

        // ── T#69: a follower's OWN gear, snapshotted ONCE at first management ──
        // ShedOffRoleWeapon's exemption list: the Gauldurbow fix. Part C above
        // makes role inference stable; this is the belt -- whatever a follower
        // already owned the moment MFO started managing them (recruit, or an
        // existing save's first post-load service) is off limits to the shed
        // path FOREVER, role logic notwithstanding.
        //
        // THREADING: unlike every other map on this page (g_claim, g_nextTick,
        // etc. -- worker-tick-only, never touched by serialization, per the
        // comments above), this one is written by BOTH the logistics WORKER
        // (EnsureStockSnapshot, called from ServiceFollower) and the co-save's
        // Save/Load/RevertCallback (Serialization.cpp), which run on the real
        // main thread (State.h: "serialization callbacks run on main") -- a
        // DIFFERENT thread from the worker (MainThread.h/§0.37: AddTask drains
        // on BSJobs::JobThread, never main). A save can happen mid-session
        // while the worker is live, so this IS a real cross-thread map and the
        // no-lock discipline above does not apply here. Guarded by g_stockMx,
        // locked in every accessor -- never held across an engine call.
        inline std::mutex g_stockMx;
        inline std::unordered_map<RE::FormID, std::unordered_set<RE::FormID>> g_stockGear;

        // Snapshot a_follower's current weapon/armor base FormIDs as "stock",
        // but ONLY the first time -- an existing entry means this follower was
        // already snapshotted this session, or loaded from the co-save. Runtime
        // (0xFF) bases are skipped (INVARIANTS #9): a dynamic form id is
        // meaningless next session and must never be persisted.
        inline void EnsureStockSnapshot(RE::Actor* a_follower) {
            const auto id = a_follower->GetFormID();
            { std::scoped_lock lk(g_stockMx); if (g_stockGear.contains(id)) return; }   // fast path
            // Build the set with the lock RELEASED -- GetInventory() is an engine
            // call and g_stockMx must never be held across one (a main-thread
            // SaveCallback could be blocked on it).
            std::unordered_set<RE::FormID> stock;
            const auto inv = InvSnap::Items(a_follower);
            if (!inv) return;   // INVARIANTS #84: not readable yet. NO snapshot is recorded from an unread pack (it is taken once, and saved): the next call takes it
            for (auto& [obj, data] : inv) {
                if (!obj || data.first <= 0) continue;
                if (!obj->As<RE::TESObjectWEAP>() && !obj->As<RE::TESObjectARMO>()) continue;
                const auto baseID = obj->GetFormID();
                if (!Followers::IsPersistableID(baseID)) continue;   // #9: never a runtime form
                stock.insert(baseID);
            }
            std::scoped_lock lk(g_stockMx);
            if (g_stockGear.contains(id)) return;   // raced another snapshot -- keep the first
            spdlog::info("[stock] {:08X}: snapshotted {} gear item(s) at first management -- never shed",
                         id, stock.size());
            g_stockGear.emplace(id, std::move(stock));
        }

        // Is a_baseID part of a_followerID's snapshotted stock? ShedOffRoleWeapon's
        // one guard against ever giving away a follower's own gear.
        // A shared vanilla master -- common items live here, a follower's unique gear does not.
        inline bool IsVanillaMaster(RE::TESFile* a_file) {
            if (!a_file) return true;
            const std::string_view n = a_file->GetFilename();
            return n == "Skyrim.esm" || n == "Update.esm" || n == "Dawnguard.esm" ||
                   n == "HearthFires.esm" || n == "Dragonborn.esm";
        }

        inline bool IsStockGear(RE::FormID a_followerID, RE::FormID a_baseID) {
            {
                std::scoped_lock lk(g_stockMx);
                const auto it = g_stockGear.find(a_followerID);
                if (it == g_stockGear.end() || it->second.count(a_baseID) == 0) return false;
            }
            // In the snapshot -- but PROTECT it only if it is a SIGNATURE/unique piece, not
            // a standard common item (marth: Auri's plain Iron Daggers should sell; her Bow /
            // Jesper's Armor stay). Signature = artifact/quest, OR enchanted, OR the item
            // comes from the follower's OWN plugin (marth: a follower's unique gear lives in
            // the follower's ESP; common items come from Skyrim.esm / the DLC masters).
            auto* form = RE::TESForm::LookupByID(a_baseID);
            if (!form) return true;                          // unresolved -> conservative keep
            if (Catalog::IsExcluded(a_baseID)) return true;  // artifact / quest
            if (auto* w = form->As<RE::TESObjectWEAP>(); w && w->formEnchanting) return true;
            if (auto* a = form->As<RE::TESObjectARMO>(); a && a->formEnchanting) return true;
            // SOURCE MATCH: item's originating plugin == the follower base-NPC's plugin, and
            // that plugin is not a shared vanilla master (so a vanilla follower's common gear
            // still sells, while a modded follower's dedicated-ESP gear is kept).
            auto* fol      = RE::TESForm::LookupByID<RE::Actor>(a_followerID);
            auto* npc      = fol ? fol->GetActorBase() : nullptr;
            auto* itemFile = form->GetFile(0);
            auto* npcFile  = npc ? npc->GetFile(0) : nullptr;
            if (itemFile && npcFile && itemFile == npcFile && !IsVanillaMaster(itemFile))
                return true;   // from the follower's OWN mod -> signature
            return false;      // standard common item -> sellable / sheddable
        }

        // EvictOldest for the Claim map -- oldest by first-seen. The FormID/time
        // overload above cannot serve it (Claim has no operator<), so this is its
        // own bounded-LRU trim, same shape.
        inline void EvictOldest(std::unordered_map<RE::FormID, Claim>& a_map) {
            if (a_map.size() <= kLruCap) return;
            auto oldest = a_map.begin();
            for (auto it = a_map.begin(); it != a_map.end(); ++it)
                if (it->second.seen < oldest->second.seen) oldest = it;
            a_map.erase(oldest);
        }

        // Econ scan cadence clocks. Namespace scope (not function-local statics) so
        // ClearTransientState wipes them on revert (Fable audit #7): FF-dynamic
        // follower IDs get reused, so a stale 2/8/12 s cooldown must not carry
        // into the next save, and the pair map must not grow unbounded across one.
        inline std::unordered_map<RE::FormID,   Clock::time_point> g_econScan;    // per-follower 2 s
        inline std::unordered_map<RE::FormID,   Clock::time_point> g_econTrade;   // per-follower 8 s
        inline std::unordered_map<std::uint64_t, Clock::time_point> g_econPair;   // per-(follower,vendor) 12 s

        // [L] glyph reliability fix (marth 2026-09-06): stamped ONLY at a confirmed
        // acquisition (LootNearby's own true return, the loose-item Activate
        // readback's inventory delta, StripCorpse's `moved`) -- never at the
        // travel-slot claim, which is neither necessary nor sufficient for a real
        // pickup. Holds an "expires at" time_point exactly like g_econTrade above;
        // Logistics::JustLooted (Logistics.cpp) sizes the window from the real
        // round-robin cadence (partySize * kPumpMs), not a guessed constant.
        inline std::unordered_map<RE::FormID, Clock::time_point> g_justLooted;

    // ── cross-module helper declarations ────────────────────────────────
    // Defined at namespace scope in the named module; every other module
    // calls through these. Default arguments live HERE (the definitions
    // carry none -- C++ forbids repeating them).

    // defined in Logistics_Loot.cpp
    int  AmmoCount(RE::Actor* a_actor, bool a_wantBolt);
    bool FitsCarryWeight(RE::Actor* a_follower, float a_addWeight);
    bool LootAmmo(RE::Actor* a_follower, RE::TESObjectREFR* a_src, bool a_wantBolt,
                  bool a_peek = false);
    ArmorPref ArmorPrefFor(RE::Actor* a_follower);
    float ArmorScore(RE::Actor* a_follower, RE::TESObjectARMO* a_armo);
    // a_clothing: the follower is on the mage line (UsesMageClothing) -- the [armor] line names the CLOTHING category.
    void LogArmorClassIfChanged(RE::Actor* a_follower, const ArmorPref& a_pref, bool a_clothing = false);
    bool ArmorIsBetter(RE::Actor* a_follower, RE::TESObjectARMO* a_armo);
    // a_wornCounts (optional): a worn piece it returns FALSE for counts as a BARE slot, so it never holds the slot
    // against a candidate (a worn museum relic: EquipAuthority.cpp RelicOffBody). nullptr = every worn piece counts.
    bool ArmorIsBetter(const ArmorPref& a_pref, RE::Actor* a_follower, RE::TESObjectARMO* a_armo,
                       const std::function<bool(RE::TESObjectARMO*)>* a_wornCounts = nullptr);
    bool CarriesSlotArmorAtLeast(const ArmorPref& a_pref, RE::Actor* a_follower,
                                 RE::TESObjectARMO* a_armo);
    bool ArmorWontRender(RE::Actor* a_actor, RE::TESObjectARMO* a_armo);   // playable foreign piece that draws nothing on his race: never worn, sells (Gear.cpp)
    bool KeepHeadClear(RE::Actor* a_actor);   // true = a socketed piece was held (GemRules), retry later
    WeaponRoles ComputeWeaponRoles(RE::Actor* a_follower, const FollowerState& a_state);
    AmmoOwned   CountAmmoOwned(RE::Actor* a_follower);   // same family test ComputeWeaponRoles uses
    Progression::StyleVotes StyleVotesFor(RE::Actor* a_follower);
    bool StyleVotesReady(RE::Actor* a_follower);   // the perk-vote mirror has been tallied at least once (Gear.cpp)
    // defined in logistics/Gear.cpp: the gem reconcile's preferences, incl. the F3 perk direction
    // (skill bits + owned perk ranks) from the equip side's own answers (ComputeWeaponRoles, ArmorPrefFor,
    // StyleVotesFor, TopTwoSchoolMask). WORKER, like they are.
    MEOBridge::GemReconcilePrefs GemReconcilePrefsFor(RE::Actor* a_follower, const FollowerState& a_state);
    bool IsCreatureWeapon(const RE::TESObjectWEAP* a_w);
    // Card G16's class reads (EquipAuthority.cpp), shared with logistics/Storage.cpp (feat/offclass-storage). WORKER, like G16.
    //   ClassWeaponBit: the Classes::Weapon bit a weapon belongs to (0 = fists / unknown: never off-class).
    //   ClassSet: the follower's equipped class weapon set, 0 = unrestricted (no class, tree off, T1, Dragonborn).
    std::uint16_t ClassWeaponBit(const RE::TESObjectWEAP* a_w);
    std::uint16_t ClassSet(RE::FormID a_follower);
    bool IsCreatureArmor(const RE::TESObjectARMO* a_armo);
    RE::TESObjectARMO* WornInLogicalSlot(RE::Actor* a_follower, int a_logicalSlot);
    bool AcquireEquip(RE::Actor* a_follower, RE::TESBoundObject* a_item,
                      RE::TESObjectREFR* a_src, RE::TESObjectWEAP* a_myWeap,
                      bool a_forceStock);
    bool IsJewelryPiece(RE::TESObjectARMO* a_armo);
    bool Po3Present();
    bool InPlayerHome();
    bool PlayerIsConsidering(RE::FormID a_sourceID);
    bool ClaimRejected(RE::FormID a_id, const RE::NiPoint3& a_srcPos,
                       const RE::NiPoint3& a_playerPos, Clock::time_point a_now);
    bool LootHere(RE::Actor* a_follower, RE::TESObjectREFR* a_ref,
                  Category a_cat, RE::ActorValue a_want);
    float NavmeshReach(RE::Actor* a_follower, RE::TESObjectREFR* a_ref);
    // logistics/LootReach.cpp: navmesh CONNECTIVITY (follower tri -> ref tri). Island only when PROVEN
    // disconnected inside fully-read meshes; every doubt is Unknown (proceed as before). WORKER.
    enum class NavConn { Connected, Island, Unknown };
    NavConn NavConnected(RE::Actor* a_follower, RE::TESObjectREFR* a_ref);
    bool    NoteUnreachableOnce(RE::FormID a_ref);   // true the first time per ref (log once)
    void    ClearUnreachableLog();                   // revert
    bool LooseRef(RE::TESObjectREFR* a_ref);
    bool HasLoot(RE::Actor* a_follower, RE::TESObjectREFR* a_ref,
                 Category a_cat, RE::ActorValue a_want);   // Logistics_Loot.cpp (the scan's peek)
    bool PlayerActivelyStealthing();
    bool LootNearby(RE::Actor* a_follower, Category a_cat, Clock::time_point a_now,
                    RE::ActorValue a_potionWant = RE::ActorValue::kNone,
                    LootMode a_mode = LootMode::kNormal);
    // IAUS LOOTING (logistics/LootNeed.cpp, ClickUp 1dfcuabd18f). WORKER only, inside ServiceFollower (g_svc set).
    //   IausLootOn: bIausLoot && bIausAvailable && the follower's Sentient AI switch (FollowerState::iausCombat) && mfoEnabled.
    //   IausLootPlan: the loot categories worth taking NOW by his inventory, best score first (iaus/LootNeed.h ScoreLootKind); logs
    //     each category's take / leave with its reasons ([iaus-loot], rate-limited).
    //   LootConsumablesNeed: the Potions category's item filter while IAUS looting is on (LootHere / HasLoot): every ALCH, food and
    //     poisons included, scored by ScoreConsumable; the theft gate decides every take, as in LootPotions.
    bool IausLootOn(const FollowerState& a_state);
    // town redo T1: the per-tick cached LootInv (LootNeed.cpp ReadLootInv, keyed on g_svcSeq + the follower, dropped by IausLootInvDirty). The ONE
    // stock reader the town side reads (plan trap 3). WORKER only, inside ServiceFollower (it reads the live WorthTable). Sound with Sentient AI off:
    // ReadLootInv reads no iausCombat (verified T1 step 3).
    const Iaus::LootInv& CachedLootInvOf(RE::Actor* a_actor, const FollowerState& a_state);
    // IAUS TOWN (town redo T1, logistics/TownPlan.cpp, iaus/TownNeed.h; ClickUp 1dfcuabd3m2). WORKER only.
    //   IausGlobal: bIausTown && bIausAvailable (Trip::Plan's switch: every Plan caller runs inside ServiceFollower past its mfoEnabled return).
    //   IausOn: IausGlobal && mfoEnabled. It does NOT read iausCombat (marth 11-30: town is IAUS whatever the Sentient AI box says).
    //   Needs: the buy needs from his stock and his restock targets (TownWants), as TradeBridge::NeedCat (kind, quota = target - have). a_log: one
    //     "[town] <id> wants: ..." line (the plan, not the proximity probe).
    //   NoteStock: the usage / accrual ledger's sampler (Service.cpp before Errand::Tick, every service tick: a restock in progress is checked on
    //     EVERY call, the stock is sampled every TownTuning::usageSampleSec).
    //   NoteRestock: a restock began: Errand.cpp StartTrip (a trip) and Economy.cpp at a proximity trade's dispatch tell the ledger, so neither a trip
    //     that leaves his tick at once nor a trade whose goods land before his next tick is ever booked as accrual.
    //   Forget: dismissal / MFO off (Upkeep.cpp OnFollowerRemoved). ClearTransientState: the ledger is session state (Upkeep.cpp's logistics reset).
    //   MinSellGold / MinPurse: the sell-reason and wish-purse thresholds Trip::Plan applies, given the INI value (iErrandMinSellGold / iErrandMinPurse):
    //     the INI value with IAUS town off; under it the town.txt row, or the INI value when the user changed the key from its default
    //     (Config::kErrandMinSellGoldDefault / kErrandMinPurseDefault) while the row is at its shipped value. Trip::Plan and Errand.cpp's "no
    //     errand" line both read these (one rule).
    namespace Town {
        bool IausGlobal();
        int  MinSellGold(int a_ini);
        int  MinPurse(int a_ini);
        bool IausOn(const FollowerState& a_state);
        std::vector<TradeBridge::NeedCat> Needs(RE::Actor* a_follower, const FollowerState& a_state, bool a_log);
        // His restock target for arrows (a_bolt false) or bolts: the obsolete-ammo SALE keeps this many (Economy.cpp), so town never buys what the
        // next sale sells back (the target can sit above AmmoKeepTarget by his usage). 0 = not his kind.
        int  AmmoTarget(RE::Actor* a_follower, const FollowerState& a_state, bool a_bolt);
        void NoteStock(RE::Actor* a_follower, const FollowerState& a_state, Clock::time_point a_now);
        void NoteRestock(RE::FormID a_follower);
        void Forget(RE::FormID a_follower);
        void ClearTransientState();
        // (the DEV seam Town::DevNeeds is declared in Logistics.h: the self-tests include only the public header)
    }
    // STEAL FOLLOWS LOOT (marth 2026-11-30: "With current rules (never steal if get caught, making getting caught impossible) stealing has the same rules
    //   as looting"; replaces the 11-13 thief-need rule): IausLootPlan appends Category::Steal for a sneaking Thief-line follower (his class ships an
    //   act.steal default) whenever looting takes any kind he may steal (iaus/LootNeed.h StealLootKinds / kStealMinTier). While
    //   g_iausStealScan is set (IausStealScope, the IAUS passes' LootNearby(Steal) calls) LootScan's Steal case runs, per OWNED loose ref, the loose
    //   test of each kind IausStealLootCats names (the SAME per-category test free looting runs) and IausNeedStealWants takes it iff one of them
    //   does; every verdict logs [loot] thief-need. The existing steal road does the rest (sneaking, Steal::LooseBarred, the witness pre-check at
    //   arrival, Steal::CheckNow at the write). The act.steal ROW's own scan (flag clear) is unchanged. Worker only.
    inline bool g_iausStealScan = false;
    struct IausStealScope {
        bool prev;
        explicit IausStealScope(bool a_on) : prev(g_iausStealScan) { g_iausStealScan = a_on; }
        ~IausStealScope() { g_iausStealScan = prev; }
        IausStealScope(const IausStealScope&) = delete;
        IausStealScope& operator=(const IausStealScope&) = delete;
    };
    // MAY HE STEAL KIND K (marth 11-30: "Only t3 and up thieving classes will steal valuables and coin"; jewellery too; classes OFF: "Whatever the
    //   gambit says to steal, the follower will try"). StealClassTier: Iaus::kStealNoClassGate with the class system off or no class equipped, 0 for an
    //   equipped class that does not ship act.steal, else that thieving class's tier. Every steal road feeds it to iaus/LootNeed.h MayStealKind, the
    //   ONE reader (IausStealLootCats / IausLootPlan via StealLootKinds, LootScan.cpp's act.steal superset, Steal.cpp's owned-chest take). Any thread
    //   (Classes reads lock inside).
    int  StealClassTier(RE::FormID a_follower);
    std::vector<Category> IausStealLootCats(RE::Actor* a_follower, const FollowerState& a_state);
    bool IausNeedStealWants(RE::Actor* a_follower, RE::TESObjectREFR* a_ref, RE::TESBoundObject* a_base, const std::vector<Category>& a_cats,
                            const std::function<bool(Category)>& a_looseTakes);
    // THE RANKED KEEP's sell half (marth 11-30 "Rank + sell displaced"; iaus/LootNeed.h BuffObsolete): the buff potions his ranked keep calls OBSOLETE
    //   now (base form, count), for Economy.cpp's sell list. Empty unless IAUS looting is on for him. WORKER (reads InvSnap).
    struct ObsoleteBuff { RE::TESBoundObject* obj = nullptr; std::int32_t count = 0; };
    std::vector<ObsoleteBuff> ObsoleteBuffPotions(RE::Actor* a_follower, const FollowerState& a_state);
    std::vector<Category> IausLootPlan(RE::Actor* a_follower, const FollowerState& a_state);
    bool LootConsumablesNeed(RE::Actor* a_follower, RE::TESObjectREFR* a_src, bool a_peek);   // a_peek: no [iaus-loot] line (F8)
    //   IausLootInvDirty: drop the per-tick inventory read after a real take (F4). IausLootValuablesTake: the valuables category verdict
    //     is TAKE (GemRules' sell-gambit stand-in, F6). IausLooseConsumableWanted: a loose potion / food on a surface passes the same
    //     per-item scorer (F7), no log.
    void IausLootInvDirty();
    bool IausLootValuablesTake(RE::Actor* a_follower, const FollowerState& a_state);
    bool IausLooseConsumableWanted(RE::Actor* a_follower, RE::AlchemyItem* a_alc);
    bool StripCorpse(RE::Actor* a_follower, const FollowerState& a_state,
                     RE::TESObjectREFR* a_corpse, Clock::time_point a_now,
                     bool* a_leftWaiting = nullptr, bool* a_guardHeld = nullptr);
    // a_guardHeld: set when ANY theft-gate guard check (the outer one, or a LootHere / Take one inside) refused this visit. A guard-held
    // body is waiting, never DONE; a_leftWaiting is set with it, so the dibs-only callers still keep the body. TheftGate::GuardRefusalInfo says why.
    bool RunExcursionScan(RE::Actor* a_follower, const FollowerState& a_state,
                          Clock::time_point a_now);
    // logistics/StuckAtOrigin.cpp: a follower whose loot targets all BLOCK within ~300 u of one point is stuck
    // himself. NoteBlock (a static-block end, WORKER) returns true when the run reaches kStuckTargets (2) ends, the same target counting again (and
    // logs the ERROR + opens the episode); Cooldown gates new loot excursions; Tick runs the strict 'really stuck' check + the door rescue; Clear is the revert path.
    bool StuckAtOriginNoteBlock(RE::Actor* a_follower, RE::FormID a_target, const RE::NiPoint3& a_blockPos,
                                Clock::time_point a_now);
    bool StuckAtOriginRepeatsBlock(RE::FormID a_follower, const RE::NiPoint3& a_blockPos, Clock::time_point a_now);   // pure: a recent end of his within LootTuning::gateRepeatU of this point?
    void StuckAtOriginResetRun(RE::FormID a_follower);   // a pickup / non-GATED end breaks the "consecutive" run
    void StuckAtOriginTick(RE::Actor* a_follower, Clock::time_point a_now);   // every logistics service: the strict check + rescue
    bool StuckAtOriginCooldown(RE::Actor* a_follower, Clock::time_point a_now);   // pure query: loot suppressed?
    void ClearStuckAtOrigin();
    bool IsValuableMisc(RE::TESBoundObject* a_obj);
    bool DropObjectAt(RE::Actor* a_fol, RE::TESBoundObject* a_item, RE::ExtraDataList* a_xl,
                      const RE::NiPoint3& a_loc, const RE::NiPoint3& a_rot);   // Upkeep.cpp: exact-position engine drop (GemRules)
    bool ValuableRatioClears(float a_value, float a_weight);   // the loot-valuables gambit's value/weight rule (Config::g_valuablesRatio)
    bool IsQuestObjectInstance(const InvSnap::Entry* a_entry);
    bool IsQuestObjectRef(RE::TESObjectREFR* a_ref);
    bool LooseSpecialItemBlocked(RE::TESObjectREFR* a_ref, RE::FormID a_formId);

    // defined in Logistics_Loot_Equipment.cpp (split out of Logistics_Loot.cpp,
    // 2500-line hard rule) -- the EquipmentContext type itself lives above,
    // WeaponRoles-adjacent, since both TUs construct/consume it by value.
    bool LootEquipment(RE::Actor* a_follower, RE::TESObjectREFR* a_src, bool a_peek = false);
    EquipmentContext BuildEquipmentContext(RE::Actor* a_follower);   // reads g_svc
    EquipmentContext BuildEquipmentContext(RE::Actor* a_follower, const FollowerState* a_state);
    bool LooseEquipmentQualifies(RE::Actor* a_follower, RE::TESBoundObject* a_obj,
                                 const EquipmentContext& ctx);

    // defined in Logistics_Cast.cpp
    RE::ActorValue TargetMagicSchool(const FollowerState& a_state, int& a_castGambits);
    bool HasCastGambit(const FollowerState& a_state);
    bool IsNecromancerFollower(const FollowerState& a_state);
    bool IsCasterFollower(const FollowerState& a_state);
    // Mage CLOTHING mode (equip/clothing decisions only): caster AND class-by-skill. See Cast.cpp.
    bool UsesMageClothing(const FollowerState& a_state, RE::Actor* a_follower);
    // Does the armor choice (the declared GearSlate) keep this worn piece? EquipAuthority.cpp.
    bool DeclaredSetKeeps(RE::Actor* a_follower, const FollowerState& a_state, RE::TESObjectARMO* a_worn);
    // The ring / amulet the armor choice declares (null = none), so the sell keep set protects them. EquipAuthority.cpp.
    void DeclaredJewelry(RE::Actor* a_follower, const FollowerState& a_state, RE::TESObjectARMO*& a_outRing, RE::TESObjectARMO*& a_outAmulet);
    std::uint8_t TopTwoSchoolMask(RE::Actor* a_follower);
    void LearnCarriedTomes(RE::Actor* a_follower);
    const char* SchoolName(RE::ActorValue a_school);
    bool ContainsNoCase(const char* a_hay, const char* a_needle);
    RE::ActorValue SchoolFromKeywords(const RE::BGSKeywordForm* a_kwf);
    std::string KeywordCsv(const RE::BGSKeywordForm* a_kwf);
    RE::ActorValue EffectBoostSchool(const RE::EffectSetting* a_mgef);

    // defined in Logistics_Economy.cpp
    void LogMageApparelDiag(RE::TESObjectARMO* a_armo, RE::ActorValue a_school);
    void UnlockCollegeTomes();
    void EquipBestOwnedGear(RE::Actor* a_follower, const FollowerState& a_state);
    // TOWN ERRAND mode of the probe (logistics/Errand.cpp, ClickUp 86e3t1mx7 R1a). Null (the default) = the
    // legacy proximity trade, byte-for-byte the old path. Non-null: no scan clock, no cell walk -- the
    // candidates are `vendors` (loaded vendor actors the errand catalog accepted) and everything else
    // (follower-side state, VEND filter, SkipTrade, VendorTrade) is the SAME code. kPlan evaluates every
    // candidate into `verdicts` (parallel-ish: one per candidate that got past the faction / chest checks)
    // and dispatches nothing; kExecute dispatches the one trade (dispatched=true) exactly as the legacy path.
    struct ErrandProbe {
        enum class Mode { kPlan, kExecute } mode = Mode::kPlan;
        std::vector<RE::ActorHandle> vendors;                  // IN
        struct Verdict {                                       // OUT (kPlan; skipped=evaluated but SkipTrade said no)
            RE::FormID    vendor = 0;
            RE::FormID    chest = 0;
            bool          evaluated = false;
            bool          skipped = false;                     // SkipTrade said no: a memoed empty trade / nothing to do
            int           sellRows = 0;
            std::int64_t  sellValue = 0;                       // sum of unit price x count over the rows THIS vendor accepts
            std::uint32_t needKinds = 0;                       // bit n = a TradeBridge::NeedCat::Kind n supply need
            bool          wishGear = false, wishApparel = false, wishTome = false;
            int           purse = 0;
            std::int32_t  chestGold = -1;                      // the chest's last-seen barter gold (-1 unknown)
        };
        std::vector<Verdict> verdicts;
        bool dispatched = false;                               // OUT (kExecute)
        // OUT (kExecute with a share): the sell candidates (every follower-side guard cleared) that are NOT in the share's rows. The caller drops those another stop of
        // the trip holds; the rest are LATE sells nobody plans (Reopen::NoteLate). Base FormIDs.
        std::vector<RE::FormID> unplanned;
        int  deferred = 0;                                     // OUT (kPlan): vendors skipped this pass for a pending price refresh (F1: the planner must re-plan, not commit without them)
    };
    void EconomyProbe(RE::Actor* a_follower, const FollowerState& a_state,
                      Clock::time_point a_now, ErrandProbe* a_errand = nullptr);
    // ── APMF EQUIP AUTHORITY (feat/mfo-equip-authority, 2026-09-15), defined in
    // Logistics_Economy.cpp beside EquipBestOwnedGear (full doc there). Declared
    // in THIS header, not Logistics.h, because the only non-Logistics caller is
    // Actuation.cpp (the combat weapon events), which already includes it.
    // The judged armor pick, factored out of EquipBestOwnedGear verbatim so the
    // declaration names exactly what that pass would wear.
    RE::TESBoundObject* ComputeOwnedGearPick(RE::Actor* a_follower, const FollowerState& a_state,
                                             ArmorPref& a_outPref, bool& a_outMageMode);
    // EquipAuthorityLive / RefreshEquipDeclaration / LiveBoundWeapons / ResendEquipDeclaration: public, Logistics.h (MFO-B19).
    void ForgetEquipDeclaration(RE::FormID a_follower);   // one follower's change detector (dismiss)
    void ClearEquipDeclarations();                        // all (revert / load)

    // ── added by the wave-2 folder split (2026-09-25): helpers that were
    // file-local BY POSITION (defined above their only caller in the same TU)
    // and now cross a file boundary. Declarations only; no default arguments.

    // defined in logistics/Upkeep.cpp, called by ServiceFollower
    bool EquipTorch(RE::Actor* a_follower);
    // standing torch declaration (feat/mfo-torch-ch17): read by RefreshEquipDeclaration (logistics/EquipAuthority.cpp)
    RE::FormID TorchDeclaredFor(RE::Actor* a_follower, const FollowerState& a_state, bool a_leftFree);   // the Light to declare, 0 = none; logs start/stop
    void ForgetTorchRule(RE::FormID a_follower);
    void ClearTorchRules();
    void HealExcludedWeapon(RE::Actor* a_follower);
    bool ShedOffRoleWeapon(RE::Actor* a_follower, const FollowerState& a_state);
    void MarkJustLooted(RE::FormID a_id, Clock::time_point a_now);

    // defined in logistics/LootTake.cpp, called by logistics/LootScan.cpp
    bool IsDrinkablePotion(RE::AlchemyItem* a_alc);
    bool IsCoinLoot(RE::TESBoundObject* a_obj);
    bool IsCoinModCoin(const RE::TESForm* a_obj);                                   // COIN's coin list (86e3f9pkg)
    bool IsCoinPurseFlora(RE::TESObjectREFR* a_ref, RE::TESBoundObject* a_base);    // an un-harvested COIN purse
    std::int32_t CoinCount(RE::Actor* a_actor);                                     // Gold001 + coin items
    const char* LooseRefBarred(RE::TESObjectREFR* a_ref);                           // the loose-item source bar
    bool IsSoulGemItem(RE::TESBoundObject* a_obj);
    bool IsIngredientItem(RE::TESBoundObject* a_obj);
    bool RefInPlayerStorage(RE::TESObjectREFR* a_ref);
    bool IsLOTDDropOff(RE::TESObjectREFR* a_ref);
    bool IsFactionServiceContainer(RE::TESObjectREFR* a_ref);   // a faction's VENC / STOL / PLCN container: never a source

    // defined in logistics/Lockpick.cpp (LP-M1, follower lockpicking of chests; replaces the
    // old LockPickable). Worker-only; see that file's banner.
    namespace Lockpick {
        // The scan's lock gate: may this follower attempt this locked ref? Logs each refusal
        // reason once per (follower, lock). Read-only.
        // a_allowOwned (batch L, card G14): an owned / off-limits CHEST is admitted through Steal::Check; a_pending is then set when the
        // pre-check has no answer yet (no verdict: retry). Never a door. Passed by act.pick_locks alone (Q-L-6, marth 2026-11-12: pick +
        // steal the contents of an owned chest, Steal::TakeOwnedContents); every other category keeps #22e.
        bool Admit(RE::Actor* a_follower, RE::TESObjectREFR* a_ref, Clock::time_point a_now,
                   bool a_allowOwned = false, bool* a_pending = nullptr);
        enum class StepResult {
            kProceed,   // the lock is open (picked, keyed, or already unlocked): transfer now
            kHold,      // the attempt is in progress: do nothing else this tick
            kRefused,   // refused or failed: skip this ref (the caller blocklists it transiently)
        };
        // The excursion's ARRIVAL at a locked ref. a_excursionEnd = the excursion cap's end.
        StepResult Step(RE::Actor* a_follower, RE::TESObjectREFR* a_ref, Clock::time_point a_now,
                        Clock::time_point a_excursionEnd, bool a_allowOwned = false);
        // Abandon (release the hold, consume nothing) every job its excursion no longer drives.
        void SweepStale(Clock::time_point a_now);
        void Abort(RE::FormID a_follower, const char* a_why);
        void Clear();   // revert / load
        // LP-M2 (doors): at a GATED verdict with no actor in front (Service.cpp's M1 block
        // reaction, after MarkGated), look for a LOCKED DOOR at the block point a_blockPos on
        // the way to a_target. If one is found and admitted, the slot's leg is retargeted to
        // it (RetargetExcursionLeg) and true is returned: the arrival step then picks it, and
        // its Unlock's lock-changed event re-admits the gate (Sinks.cpp GateSink). Never for a
        // leg whose target is itself a door (no door-behind-a-door chains this round).
        bool DispatchGateDoor(RE::Actor* a_follower, int a_slot, RE::TESObjectREFR* a_target,
                              const RE::NiPoint3& a_blockPos, Clock::time_point a_now);
        // Is this ref a DOOR (the arrival step opens it, there is nothing to transfer)?
        bool IsDoor(const RE::TESObjectREFR* a_ref);
        // Is a pick job running for exactly this follower + ref (the arrival step drives it to
        // its end even after the ref reads unlocked)?
        bool HasJob(RE::FormID a_follower, RE::FormID a_ref);
        // LP-M2 F-L3: true (once) when this follower's OWN job opened a_ref (picked or keyed).
        bool ConsumeOpenedByUs(RE::FormID a_follower, RE::FormID a_ref);
    }
    // defined in logistics/PickupSound.cpp (batch A 86e3haxqx): the engine pickup sound of an
    // ActivateRef MFO makes a follower do plays POSITIONALLY at him. Hold a Scope on the MAIN thread
    // around exactly that ActivateRef call; the seat (installed at plugin load) acts only inside it.
    // Inert when the seat is not installed. Not nestable (an inner Scope is a no-op).
    namespace PickupSound {
        class Scope {
        public:
            Scope(RE::FormID a_follower, RE::FormID a_ref, bool a_flora);
            ~Scope();
            Scope(const Scope&) = delete;
            Scope& operator=(const Scope&) = delete;
        private:
            bool owner_ = false;
        };
    }
    // defined in logistics/LootScan.cpp: retarget an in-flight excursion's leg (the scan's
    // excursion branch and the lockpick door leg share it). a_point (LP-M2): walk to that WORLD
    // POINT instead of to a_ref (ch.19 kTravel_ToPosition; refused on the MFO-package road),
    // while a_ref stays the leg's target for the arrival step.
    bool RetargetExcursionLeg(RE::Actor* a_follower, int a_slot, RE::TESObjectREFR* a_ref,
                              Category a_cat, RE::ActorValue a_want, float a_df, Clock::time_point a_now,
                              const RE::NiPoint3* a_point = nullptr);
    bool TierReleased(Category a_cat, RE::TESObjectREFR* a_src,
                      const RE::NiPoint3& a_playerPos, Clock::time_point a_now);

    // defined in logistics/EquipAuthority.cpp, called by EconomyProbe
    bool IsPlayerPick(RE::FormID a_follower, RE::FormID a_form);

    // defined in logistics/Lotd.cpp (LOTD awareness): the Category::Museum looter,
    // called through LootHere / HasLoot like every other category's.
    bool LootMuseum(RE::Actor* a_follower, RE::TESObjectREFR* a_src, bool a_peek = false);
    // The route-2b twin: a LOOSE ref whose base the museum still needs (86e3f9pkg).
    bool LooseMuseumQualifies(RE::TESObjectREFR* a_ref, RE::TESBoundObject* a_base);

    // ── THE SWAP-UP RULE (86e3ebfu3, 2026-09-25), defined in logistics/SwapUp.cpp
    // (full doc there). ONE rule shared by the loot side and the economy: what a
    // follower KEEPS, and therefore what is superseded (sold at a vendor, or dropped
    // into the source while looting when carrying it no longer makes sense).

    // Weapons + armor: the keep set EconomyProbe's sell list and the loot drop read.
    // armorJudged = the armor half ran (bEconomyBuyGear); with it false `armor` is
    // empty and must not be read as "everything is superseded".
    struct KeepSet {
        WeaponRoles                                  roles;
        bool                                         armorJudged = false;
        std::unordered_set<RE::TESBoundObject*>      weapons;
        std::unordered_set<RE::TESBoundObject*>      armor;
        std::unordered_map<int, RE::TESBoundObject*> bestBySlot;   // logical-slot key -> best (worn-inferior convergence)
    };
    // a_extra: judge as if he also carried one unworn copy of it (logistics/Storage.cpp's retrieval); nullptr = his inventory exactly.
    KeepSet ComputeKeepSet(RE::Actor* a_follower, const FollowerState& a_state, RE::TESBoundObject* a_extra = nullptr);

    // THE SALE PATH'S KEEP GATES (Economy.cpp; shared by its sell loop and logistics/Storage.cpp's retrieval, 86e3t212u review F2).
    // Per-follower inputs, read once per scan. WORKER.
    struct SaleKeepGates {
        bool               equipWeaponOn = true;    // Harbinger EquipWeapon priority > 0 for MFO
        bool               equipArmorOn  = true;    // Harbinger EquipArmor priority > 0 for MFO
        RE::TESObjectWEAP* heldWeap[2]   = { nullptr, nullptr };   // right, left (read only when EquipWeapon is 0)
        bool               wantsRangedGambit = false;
        bool               mageModeB24   = false;   // the NARROW MFO-B24 mage mode the keep set and the loot judge use
        bool               wearsHelmets  = true;    // 86e3phy41 "Wear helmets"
    };
    SaleKeepGates BuildSaleKeepGates(RE::Actor* a_follower, const FollowerState& a_state);
    bool OffRoleLauncher(const SaleKeepGates& a_g, const WeaponRoles& a_roles, const RE::TESObjectWEAP* a_weap);
    bool WeapCannotEquip(const SaleKeepGates& a_g, RE::TESObjectWEAP* a_weap, bool a_unworn);
    bool ArmoCannotEquip(const SaleKeepGates& a_g, RE::TESObjectARMO* a_armo, bool a_unworn);
    // The sell loop's verdict for an UNWORN weapon / armor piece: true = kept (never offered).
    bool SaleKeepsUnworn(const KeepSet& a_keep, const SaleKeepGates& a_g, RE::TESBoundObject* a_obj);

    // Ammo: ranked by DAMAGE, VALUE breaking a tie, within one kind (arrows /
    // bolts), judged only for the kind the follower USES (UsesAmmoKind). He keeps
    // AmmoKeepTarget() rounds; walking his ordinary stacks best-first, the stack that
    // reaches the target is the CUTOFF and every unpinned stack ranked strictly below
    // it is obsolete (lowest first). kAmmoKeepFloor: the smallest target -- an archer
    // whose "arrows below N" rule says 10 still keeps 50 before anything is obsolete,
    // so a handful of ebony arrows never retires a quiver of steel. SPECIAL rounds
    // (projectile explosion / enchanted instance) never count and are never obsolete.
    inline constexpr int kAmmoKeepFloor = 50;
    struct AmmoStack {
        RE::TESBoundObject* obj     = nullptr;
        std::int32_t        count   = 0;
        float               dmg     = 0.0f;
        std::int32_t        value   = 0;       // per-unit instance value
        bool                held    = false;   // the follower's own (vs a body's)
        bool                worn    = false;
        bool                special = false;   // explosion projectile or enchanted: outside the ladder
        bool                pinned  = false;   // worn / special / signature / player pick / quest / excluded
    };
    struct AmmoRank {
        float        dmg   = 0.0f;
        std::int32_t value = 0;
        bool         valid = false;   // false = no cutoff (short of the target / not judged)
    };
    inline bool AmmoRankAbove(float a_dmg, std::int32_t a_val, float b_dmg, std::int32_t b_val) {
        return a_dmg > b_dmg || (a_dmg == b_dmg && a_val > b_val);
    }
    inline bool AmmoObsolete(const AmmoStack& a_s, const AmmoRank& a_cutoff) {
        // SILVER AMMO (marth 2026-10-12, Silver.cpp) is the silver slot's, outside the damage ladder's
        // retirement: never obsolete, so it is never sold or dropped into a body.
        return a_cutoff.valid && !a_s.pinned && !(a_s.obj && IsSilverAmmo(a_s.obj->As<RE::TESAmmo>())) &&
               AmmoRankAbove(a_cutoff.dmg, a_cutoff.value, a_s.dmg, a_s.value);
    }
    bool  AmmoSwapEligible(const RE::TESAmmo* a_ammo);   // playable (a bound bow's arrows are not ours)
    bool  AmmoIsSpecialBase(const RE::TESAmmo* a_ammo);  // the projectile carries an explosion
    bool  AmmoIsSpecial(const RE::TESAmmo* a_ammo, const InvSnap::Entry* a_entry);   // + an enchanted instance
    float AmmoDamage(const RE::TESAmmo* a_ammo);
    bool  UsesAmmoKind(const FollowerState* a_state, const WeaponRoles& a_roles, bool a_wantBolt);
    // 0 = not judged (a_usesKind false): never shed, never sold.
    int   AmmoKeepTarget(const FollowerState* a_state, bool a_wantBolt, bool a_usesKind);
    std::vector<AmmoStack> HeldAmmo(RE::Actor* a_follower, bool a_wantBolt);
    AmmoRank AmmoCutoff(std::vector<AmmoStack>& a_pool, int a_target);   // sorts a_pool best-first
    std::vector<AmmoStack> ObsoleteHeldAmmo(RE::Actor* a_follower, bool a_wantBolt, int a_target);
    // Shop: the weakest tier he relies on (a_outBar) and how many rounds above it
    // would carry the whole target (a_outQty). False = nothing held / nothing to buy.
    bool  AmmoUpgradeBar(RE::Actor* a_follower, bool a_wantBolt, int a_target,
                         AmmoRank& a_outBar, std::int32_t& a_outQty);
    // Loot: take the body's ammo the rule keeps (restock: >= his worst held; upgrade:
    // > the bar), best-first under the carry weight, then drop what became obsolete
    // back into a_src, lowest first. a_peek: would it take anything (no move)?
    bool  SwapUpAmmoFrom(RE::Actor* a_follower, RE::TESObjectREFR* a_src, bool a_wantBolt,
                         int a_target, bool a_upgradeOnly, bool a_peek);
    // The rule's take side, shared by SwapUpAmmoFrom and the loose-ammo branch (86e3f9pkg).
    std::vector<AmmoStack> SwapUpAmmoTakeSet(RE::Actor* a_follower, bool a_wantBolt, int a_target,
                                             bool a_upgradeOnly, const std::vector<AmmoStack>& a_body,
                                             const std::vector<AmmoStack>* a_held = nullptr);
    // Route 2b: a LOOSE ammo ref qualifies iff the RESTOCK take would take it (86e3f9pkg).
    // a_held = HeldAmmo(a_follower, a_wantBolt), read once per scan by the caller.
    bool  LooseAmmoQualifies(RE::Actor* a_follower, RE::TESObjectREFR* a_ref, RE::TESAmmo* a_ammo,
                             bool a_wantBolt, int a_target, const std::vector<AmmoStack>& a_held);
    // The ch.17 declaration's minimum stack: a better stack is declared over the
    // worn one only when it holds at least this many rounds (MFO-B44, see
    // RefreshEquipDeclaration rule 2).
    inline constexpr std::int32_t kAmmoDeclareMin = 20;
}
