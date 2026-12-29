// logistics/Storage.cpp -- OFF-CLASS STORAGE (ClickUp 86e3t212u). Header: Storage.h (the rulings, threading, contracts).
// Design + seats: Docs/research/2026-11/offclass-storage-design.md. Co-save layout: Serialization.h ('STOR' v1).
//
// RULES KEPT (CLAUDE.md):
//   * co-save: 'STOR' is a NEW independent record. Readers for every shipped version forever (#12), every count bounded (#11),
//     every FormID ResolveFormID'd with an unresolvable one DROPPED (#8), no 0xFF id written (#9). Snapshot under the mutex,
//     write from the copy (never a lock across WriteRecordData).
//   * threading: the worker owns the live path; the table has its own LEAF mutex; no native inventory mutation of an unloaded
//     container (the VM RemoveItem road, Papyrus::DispatchMoveItem).
//   * no list-specific data: the chest is MFO's own record (MFO.esp 0x919).
//   * followers never commit detected crimes: the chest is an unowned ref in an unowned MFO cell, moved by script RemoveItem,
//     which reaches no steal alarm (Linux-Native-Tools crime-and-theft-alarms.md section 1, the MFO_Trade precedent).
//   * never mask a failure: every move is confirmed from the follower's own count; a move that did not land is a WARN and the
//     entry is dropped or retried by rule, never assumed.
//
// BESIDE MEO (StorageRules.h): a container is where MEO converts enchanted generics, so a base it would convert never goes into the
// chest (MayGoIntoChest, asked on every road in), and an entry an older version stored is re-pointed at the converted piece when
// that can be told apart (ConvertedTo: one copy, carrying MEO's mark). An entry whose piece is gone from the chest does not count
// as stored (StandingOf). Without MEO none of this does anything and the chest is never read.
//
// THE CHEST IS SHARED by every follower. Two followers may each store a copy of one base: each tracks his own entry and each
// move is confirmed by HIS count, never by the chest's. A retrieval takes "one copy of the base" out of the chest, which is any
// copy of that base in it: with identical base forms that is the same item, but instance data (a temper level, a gem) can
// differ between two followers' copies of one base. That is the documented limit (design doc 0a).
#include "PCH.h"
#include "Storage.h"
#include "StorageRules.h"         // may a piece go into the chest beside MEO, and which piece in it is a converted one

#include "Logistics_internal.h"   // ClassWeaponBit / ClassSet, ComputeWeaponRoles, WeaponScore, ArmorScore, the keep set + its gates
#include "Pricing.h"
#include "Papyrus.h"
#include "Config.h"
#include "Forms.h"                // g_storageChest (MFO.esp 0x919)
#include "Followers.h"            // IsPersistableID (#9)
#include "Serialization.h"        // kRecStorage / kStorageVersion, CoSaveBuffer
#include "apmf/APMFBridge.h"      // InCombat (a Harbinger substrate is not combat)
#include "classes/Classes.h"

#include <algorithm>
#include <format>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

#include <spdlog/spdlog.h>

namespace MFO::Logistics::Storage {

    namespace {
        // #11 bounds of the record (writer and reader use the same ones).
        constexpr std::uint32_t kMaxSavedFollowers   = 4096;   // the FLWR / PGIV bound
        constexpr std::uint32_t kMaxItemsPerFollower = 16;     // one per Bucket (15 buckets)
        static_assert(static_cast<std::uint32_t>(Bucket::kCount) - 1 <= kMaxItemsPerFollower);

        // Cadences. A move is a VM dispatch: its confirm window is a FLOOR far above VM latency (a busy VM queues for a few
        // seconds; 30 s is what the smith stop's ExtraHealth read-back waits for its own dispatch).
        constexpr auto kTickEvery        = std::chrono::seconds(2);
        constexpr auto kRetrieveEvery    = std::chrono::seconds(5);
        constexpr auto kConfirmWindow    = std::chrono::seconds(30);
        constexpr auto kMenuHold         = std::chrono::seconds(10);   // a confirm window never runs out while a menu is open
        constexpr auto kRetrieveBackoff  = std::chrono::minutes(5);
        constexpr int  kMaxRetrieveMisses = 3;
        constexpr auto kDecisionLogEvery = std::chrono::seconds(60);
        // How long a roster removal waits for the MFO chest to be read (its snapshot is normally built within a second). The
        // window does not run out under a pause or an inventory menu (kMenuHold, as a confirm window).
        constexpr auto kReturnWindow     = std::chrono::seconds(60);

        // An in-flight move (session-only; saved as an entry flag when a save lands in its window, and re-created from that flag
        // after the load with a FRESH window, review F4).
        enum class OpKind : std::uint8_t {
            Store,           // him -> chest: a new entry when his count falls below `before`
            Retrieve,        // chest -> him: the entry goes when his count rises above `before`
            SettleStore,     // a load restored a store in flight (kUnverified): confirmed when he carries none, else dropped at the deadline
            SettleRetrieve   // a load restored a retrieval in flight (kRetrieving): retrieved when he carries one, else stays stored
        };
        struct Op {
            OpKind            kind = OpKind::Store;
            RE::FormID        base = 0;
            std::int32_t      before = 0;       // his count of the base at dispatch
            Clock::time_point deadline{};       // 0 = not started (a settle op waits for his first loaded tick)
        };
        struct Miss { int misses = 0; Clock::time_point retryAt{}; };
        // A roster removal waiting for the chest (session-only): the bases already sent back stay claimed until it ends.
        struct PendingReturn {
            Clock::time_point              deadline{};
            std::unordered_set<RE::FormID> sent;
        };

        // LEAF mutex: never held across an engine, Papyrus or WriteRecordData call.
        std::mutex g_mx;
        Table      g_table;   // SAVED
        // Session-only (ClearTransientState).
        std::unordered_map<RE::FormID, std::unordered_set<RE::FormID>>        g_wants;    // follower -> bases held for storing
        std::unordered_map<RE::FormID, std::vector<Op>>                       g_ops;
        std::unordered_map<RE::FormID, std::unordered_set<RE::FormID>>        g_evict;     // follower -> superseded bases to bring back (in-memory only)
        std::unordered_map<RE::FormID, std::unordered_set<RE::FormID>>        g_blocked;  // a store that did not land / dispatch
        std::unordered_map<std::uint64_t, Miss>                                g_miss;     // (follower, base) retrieval misses
        std::unordered_map<RE::FormID, Clock::time_point>                      g_nextTick, g_nextRetrieve;
        std::unordered_map<RE::FormID, std::uint8_t>                           g_lastClass;
        std::unordered_set<RE::FormID>                                         g_settled;  // followers whose load flags became ops
        std::unordered_map<std::uint64_t, Clock::time_point>                   g_logNext;  // (follower, base) decision lines
        std::unordered_set<std::uint64_t>                                      g_keptSaid, g_goneSaid;   // (follower, base) once-a-session lines
        std::unordered_map<RE::FormID, PendingReturn>                          g_returns;  // removed followers still to be settled
        bool g_marginOffLogged = false;
        bool g_chestMissingLogged = false;

        std::uint64_t Key(RE::FormID a_a, RE::FormID a_b) { return (static_cast<std::uint64_t>(a_a) << 32) | a_b; }

        bool Robes() { return Config::g_mageWearRobes.load() && !Config::g_dollsMode.load(); }

        const char* NameOf(const RE::TESForm* a_f) {
            const char* n = a_f ? a_f->GetName() : nullptr;
            return n && *n ? n : "?";
        }

        RE::TESObjectREFR* Chest() { return Forms::g_storageChest; }

        // The player handles his inventory (container / gift / barter menu): a count change may be the player's, so no confirm
        // reads it and no new move starts (review F5). The predicate is the shared MFO::Logistics::InventoryMenuOpen (Logistics_internal.h).

        // ── piece classification ──────────────────────────────────────────────────────────────────────────────────
        struct Piece {
            Bucket        bucket = Bucket::None;
            std::uint16_t classBit = 0;   // weapon / shield
            std::uint8_t  kind = 0;       // armor
            bool          armor = false;  // ARMO that is not a shield
        };
        Bucket WeaponBucket(std::uint16_t a_bit) {
            switch (a_bit) {
                case Classes::Weapon::kDagger:   return Bucket::Dagger;
                case Classes::Weapon::kOneHand:  return Bucket::OneHand;
                case Classes::Weapon::kTwoHand:  return Bucket::TwoHand;
                case Classes::Weapon::kBow:      return Bucket::Bow;
                case Classes::Weapon::kCrossbow: return Bucket::Crossbow;
                case Classes::Weapon::kStaff:    return Bucket::Staff;
                default:                         return Bucket::None;
            }
        }
        // Logical armor slot, the keep set's order (SwapUp.cpp armorLogicalSlot): body, head, hands, feet; -1 = none.
        int ArmorSlot(RE::TESObjectARMO* a_ar) {
            using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
            const auto mask = static_cast<std::uint32_t>(a_ar->GetSlotMask());
            if (mask & static_cast<std::uint32_t>(Slot::kBody))  return 1;
            if (IsHeadSlotMask(mask))                            return 0;
            if (mask & static_cast<std::uint32_t>(Slot::kHands)) return 2;
            if (mask & static_cast<std::uint32_t>(Slot::kFeet))  return 3;
            return -1;
        }
        Piece Classify(RE::TESBoundObject* a_obj) {
            Piece p;
            if (!a_obj) return p;
            if (auto* w = a_obj->As<RE::TESObjectWEAP>()) {
                if (IsCreatureWeapon(w) || w->IsBound()) return p;
                p.classBit = ClassWeaponBit(w);
                p.bucket   = WeaponBucket(p.classBit);
                return p;
            }
            if (auto* ar = a_obj->As<RE::TESObjectARMO>()) {
                if (ar->IsShield()) { p.classBit = Classes::Weapon::kShield; p.bucket = Bucket::Shield; return p; }
                if (IsJewelryPiece(ar)) return p;
                const int s = ArmorSlot(ar);
                if (s < 0) return p;
                const bool rated = ar->GetArmorRating() > 0.0f;   // the keep set's split (SwapUp.cpp)
                p.armor = true;
                p.kind  = rated ? Kind::kRated : Kind::kClothing;
                static constexpr Bucket kRatedB[] = { Bucket::HeadRated, Bucket::BodyRated, Bucket::HandsRated, Bucket::FeetRated };
                static constexpr Bucket kClothB[] = { Bucket::HeadCloth, Bucket::BodyCloth, Bucket::HandsCloth, Bucket::FeetCloth };
                p.bucket = rated ? kRatedB[s] : kClothB[s];
            }
            return p;
        }

        // The STORE-side rank inside a storage bucket (only off-class pieces meet here): the keep set's weapon ranks (SwapUp.cpp
        // ComputeKeepSet), ArmorScore for a shield or rated armor (the skill-led judge), gold value for clothing.
        float StoreRank(const WeaponRoles& a_roles, const ArmorPref& a_pref, RE::TESBoundObject* a_obj, const Piece& a_p) {
            if (auto* w = a_obj->As<RE::TESObjectWEAP>()) {
                switch (a_p.bucket) {
                    case Bucket::Staff:    return static_cast<float>(std::clamp<std::int32_t>(w->GetGoldValue(), 0, 0xFFFF));
                    case Bucket::Bow:
                    case Bucket::Crossbow: return static_cast<float>(w->GetAttackDamage());
                    default:               return WeaponScore(a_roles, w);
                }
            }
            if (auto* ar = a_obj->As<RE::TESObjectARMO>()) {
                if (a_p.bucket == Bucket::Shield || a_p.kind == Kind::kRated) return ArmorScore(a_pref, ar);
                return static_cast<float>(std::max<std::int32_t>(ar->GetGoldValue(), 0));
            }
            return 0.0f;
        }

        std::int32_t CountOf(RE::Actor* a_actor, RE::TESBoundObject* a_obj) {
            if (!a_actor || !a_obj) return 0;
            return InvSnap::Items(a_actor).Count(a_obj);   // INVARIANTS #84
        }
        bool IsWornNow(RE::Actor* a_actor, RE::TESBoundObject* a_obj) {
            const auto inv = InvSnap::Items(a_actor);   // named: the view owns the snapshot the entry lives in
            const auto* e = inv.Find(a_obj);
            return e && e->IsWorn();
        }

        bool DecisionLogDue(RE::FormID a_fid, RE::FormID a_base, Clock::time_point a_now) {
            std::scoped_lock lk(g_mx);
            auto& n = g_logNext[Key(a_fid, a_base)];
            if (n.time_since_epoch().count() != 0 && a_now < n) return false;
            n = a_now + kDecisionLogEvery;
            return true;
        }

        std::uint8_t CurrentKind(RE::Actor* a_follower, const FollowerState& a_state, std::uint8_t a_eq) {
            if (a_eq < Classes::kClassCount) return KindOf(static_cast<Classes::Id>(a_eq), Robes());
            return (UsesMageClothing(a_state, a_follower) && Robes()) ? Kind::kClothing : Kind::kRated;
        }

        // Mark every OTHER entry of a_keepBase's bucket as SUPERSEDED (g_evict): Tick brings it back to the follower through the
        // ordinary retrieval dispatch + confirm, and the sale path then judges it (a piece left in the chest with no entry would
        // be lost: the chest is unreachable by the player). The entry stays in the table until that retrieval confirms.
        // Called under g_mx: it does form LOOKUPS only (TESForm::LookupByID, the form map's own reader lock; nothing takes g_mx
        // under that lock).
        void ReleaseSameBucket(std::vector<Item>& a_items, RE::FormID a_keepBase, RE::FormID a_fid) {
            const Piece kp = Classify(RE::TESForm::LookupByID<RE::TESBoundObject>(a_keepBase));
            if (kp.bucket == Bucket::None) return;
            for (const auto& i : a_items) {
                if (i.base == a_keepBase || i.flags) continue;
                auto* o = RE::TESForm::LookupByID<RE::TESBoundObject>(i.base);
                if (!o || Classify(o).bucket != kp.bucket) continue;
                if (!g_evict[a_fid].insert(i.base).second) continue;
                spdlog::info("[storage] {:08X}: '{}' superseded (a better {} is stored) -- it comes back to him from the MFO chest", a_fid,
                             NameOf(o), BucketName(kp.bucket));
            }
        }

        void DropEntry(RE::FormID a_fid, RE::FormID a_base) {   // under g_mx
            if (auto e = g_evict.find(a_fid); e != g_evict.end()) { e->second.erase(a_base); if (e->second.empty()) g_evict.erase(e); }
            if (auto it = g_table.stored.find(a_fid); it != g_table.stored.end()) {
                std::erase_if(it->second, [&](const Item& e) { return e.base == a_base; });
                if (it->second.empty()) g_table.stored.erase(it);
            }
        }

        // ── codec (one template, two carriers: the SKSE interface and CoSaveBuffer) ────────────────────────────────────
        template <class W>
        void WriteBodyT(W& a_w, const Table& a_t, LoadStats& a_st) {
            std::vector<std::pair<RE::FormID, std::vector<Item>>> fol;
            for (const auto& [fid, items] : a_t.stored) {
                if (fol.size() >= kMaxSavedFollowers) break;
                if (!Followers::IsPersistableID(fid)) { ++a_st.skippedRuntime; continue; }   // #9
                std::vector<Item> v;
                for (const auto& i : items) {
                    if (v.size() >= kMaxItemsPerFollower) break;
                    if (!Followers::IsPersistableID(i.base)) { ++a_st.skippedRuntime; continue; }
                    v.push_back(i);
                }
                if (!v.empty()) fol.emplace_back(fid, std::move(v));
            }
            a_w.WriteRecordData(static_cast<std::uint32_t>(fol.size()));
            for (const auto& [fid, v] : fol) {
                a_w.WriteRecordData(fid);
                a_w.WriteRecordData(static_cast<std::uint32_t>(v.size()));
                for (const auto& i : v) {
                    a_w.WriteRecordData(i.base);
                    a_w.WriteRecordData(i.count);
                    a_w.WriteRecordData(static_cast<std::uint8_t>(i.flags & Item::kAllFlags));
                }
            }
        }

        template <class R, class T>
        bool Rd(R& a_r, T& a_v) { return a_r.ReadRecordData(a_v) == sizeof(T); }

        template <class R>
        bool ReadBodyT(R& a_r, std::uint32_t /*a_version: v1 is the only one*/, Table& a_out, LoadStats& a_st) {
            std::uint32_t followers = 0;
            if (!Rd(a_r, followers)) { spdlog::error("[cosave] short read on STOR follower count -- ABORTING storage load"); return false; }
            if (followers > kMaxSavedFollowers) { spdlog::error("[cosave] implausible STOR follower count {} -- ABORTING storage load", followers); return false; }
            for (std::uint32_t f = 0; f < followers; ++f) {
                RE::FormID rawFid = 0; std::uint32_t n = 0;
                if (!Rd(a_r, rawFid) || !Rd(a_r, n)) { spdlog::error("[cosave] short read in STOR -- ABORTING (kept what was parsed)"); return false; }
                if (n > kMaxItemsPerFollower) { spdlog::error("[cosave] implausible STOR item count {} -- ABORTING (kept what was parsed)", n); return false; }
                RE::FormID   fid   = 0;
                const bool   fidOk = a_r.ResolveFormID(rawFid, fid);   // #8: unresolvable -> his items are read past and DROPPED
                if (!fidOk) ++a_st.droppedFollowers;
                for (std::uint32_t k = 0; k < n; ++k) {
                    RE::FormID rb = 0; std::uint16_t count = 0; std::uint8_t flags = 0;
                    if (!Rd(a_r, rb) || !Rd(a_r, count) || !Rd(a_r, flags)) {
                        spdlog::error("[cosave] short read in STOR items -- ABORTING (kept what was parsed)");
                        return false;
                    }
                    if (!fidOk) { ++a_st.droppedItems; continue; }
                    RE::FormID   base   = 0;
                    const bool   baseOk = a_r.ResolveFormID(rb, base);
                    RE::TESForm* bo     = baseOk ? RE::TESForm::LookupByID(base) : nullptr;
                    if (!bo || !(bo->As<RE::TESObjectWEAP>() || bo->As<RE::TESObjectARMO>()) || count == 0) { ++a_st.droppedItems; continue; }
                    if ((flags & ~Item::kAllFlags) != 0) { ++a_st.clampedFlags; flags &= Item::kAllFlags; }   // #11
                    if (count > 1) { ++a_st.clampedFlags; count = 1; }                                        // #11: one piece per entry
                    auto& v = a_out.stored[fid];
                    if (std::any_of(v.begin(), v.end(), [&](const Item& e) { return e.base == base; })) { ++a_st.droppedItems; continue; }
                    v.push_back(Item{ base, count, flags });
                }
            }
            return true;
        }

        // ── beside MEO ────────────────────────────────────────────────────────────────────────────────────────────
        RE::EnchantmentItem* BaseEnchantment(RE::TESBoundObject* a_obj) {
            if (auto* w = a_obj ? a_obj->As<RE::TESObjectWEAP>() : nullptr) return w->formEnchanting;
            if (auto* ar = a_obj ? a_obj->As<RE::TESObjectARMO>() : nullptr) return ar->formEnchanting;
            return nullptr;
        }

        // THE ONE READER of "may this piece go into the chest" (StorageRules.h): the hold in the sale loop and every move in ask it.
        bool MayGoIntoChest(RE::TESBoundObject* a_obj) {
            const auto* e = BaseEnchantment(a_obj);
            return Rules::MayEnterChest(MEOBridge::Available(), e != nullptr,
                                        e && e->data.spellType == RE::MagicSystem::SpellType::kStaffEnchantment);
        }

        // The ONLY road into the chest (him -> chest). False = refused (beside MEO) or not dispatched.
        bool DispatchIntoChest(RE::Actor* a_follower, RE::TESBoundObject* a_obj, RE::TESObjectREFR* a_chest) {
            return MayGoIntoChest(a_obj) && Papyrus::DispatchMoveItem(a_follower, a_obj, 1, a_chest);
        }

        // The root of a piece's record template chain (MEO's converted base of a templated generic), or null.
        RE::TESBoundObject* TemplateRoot(RE::TESBoundObject* a_obj) {
            RE::TESBoundObject* root = a_obj;
            for (int i = 0; i < 10 && root; ++i) {   // MEO's installer bounds the same walk
                RE::TESBoundObject* next = nullptr;
                if (auto* w = root->As<RE::TESObjectWEAP>()) next = w->templateWeapon;
                else if (auto* ar = root->As<RE::TESObjectARMO>()) next = ar->templateArmor;
                if (!next) break;
                root = next;
            }
            return root != a_obj ? root : nullptr;
        }

        // Could a_plain be a_lost without its enchantment?
        bool CouldBecome(RE::TESBoundObject* a_lost, RE::TESBoundObject* a_plain) {
            if (!a_lost || !a_plain || a_lost == a_plain || !BaseEnchantment(a_lost) || BaseEnchantment(a_plain)) return false;
            if (a_lost->GetFormType() != a_plain->GetFormType()) return false;
            if (Classify(a_lost).bucket != Classify(a_plain).bucket) return false;
            return a_plain == TemplateRoot(a_lost) || Rules::NamedFrom(NameOf(a_lost), NameOf(a_plain));
        }

        // Is the recorded piece a_obj really in the chest? a_held = the chest's snapshot (not read = an empty view).
        Rules::Standing StandingOf(RE::TESBoundObject* a_obj, const InvSnap::View& a_held) {
            return Rules::EntryStanding(MayGoIntoChest(a_obj), static_cast<bool>(a_held), a_held.Count(a_obj));
        }

        // The chest's snapshot, asked for only when one of a_items names a base MEO could have converted there (never without MEO).
        InvSnap::View ChestIfAtRisk(const std::vector<Item>& a_items) {
            for (const auto& i : a_items)
                if (!MayGoIntoChest(RE::TESForm::LookupByID<RE::TESBoundObject>(i.base))) return InvSnap::Items(Chest());
            return {};
        }

        bool StoreInFlight() {   // the chest's content is still changing
            const auto now = Clock::now();
            std::scoped_lock lk(g_mx);
            for (const auto& [f, v] : g_ops)
                for (const auto& op : v)
                    if (Rules::StoreStillMoving(op.kind == OpKind::Store, now > op.deadline)) return true;
            return false;
        }

        bool IsMeoMarked(const InvSnap::Copy& a_copy) {
            return a_copy.hasEnch && a_copy.ench &&
                   Rules::MeoBuiltEnchant(a_copy.ench->GetFormID(),
                                          a_copy.ench->data.flags.all(RE::EnchantmentItem::EnchantmentFlag::kCostOverride));
        }

        // a_lost (a_fid's entry) is not in the chest: the plain piece in the chest that is his, if that can be told apart from every
        // other follower's (Rules::PickConverted). a_held = the chest's snapshot. a_sent = bases a removal has already sent back.
        // A base some store op names (settled or not: it may have landed with no entry yet) counts as tracked.
        // Takes g_mx only to copy the table and those bases.
        Rules::Pick ConvertedTo(RE::FormID a_fid, RE::TESBoundObject* a_lost, const InvSnap::View& a_held, RE::TESBoundObject*& a_out,
                                const std::unordered_set<RE::FormID>* a_sent = nullptr) {
            Table table;
            std::unordered_set<RE::FormID> storing;
            {
                std::scoped_lock lk(g_mx);
                table = g_table;
                for (const auto& [f, v] : g_ops)
                    for (const auto& op : v)
                        if (op.kind == OpKind::Store) storing.insert(op.base);
            }
            std::vector<Rules::Candidate> cands;
            for (const auto& [obj, data] : a_held) {
                if (data.first <= 0 || !CouldBecome(a_lost, obj)) continue;
                Rules::Candidate c{ obj->GetFormID(), data.first,
                                    std::any_of(data.second->copies.begin(), data.second->copies.end(), IsMeoMarked) };
                c.tracked = storing.count(c.base) != 0 || (a_sent && a_sent->count(c.base) != 0);
                for (const auto& [f, items] : table.stored)
                    for (const auto& i : items) {
                        if (i.base == c.base) c.tracked = true;
                        if (f == a_fid && i.base == a_lost->GetFormID()) continue;   // the entry being looked for
                        auto* o = RE::TESForm::LookupByID<RE::TESBoundObject>(i.base);
                        if (o && a_held.Count(o) <= 0 && CouldBecome(o, obj)) c.otherClaim = true;
                    }
                cands.push_back(c);
            }
            std::uint32_t base = 0;
            const auto pick = Rules::PickConverted(cands, base);
            a_out = pick == Rules::Pick::Take ? RE::TESForm::LookupByID<RE::TESBoundObject>(base) : nullptr;
            return pick;
        }

        // One pass over a removed follower's pieces. Each is sent back from the chest (to him, else to the player), or kept recorded
        // when it cannot be settled (nothing is moved on a guess), or left for a later pass while the chest is not readable and
        // a_pastBound is false. What was sent (or can never be) leaves the table at the END of the pass, so every entry is still a
        // claim while the others are judged. True = something waits.
        bool ReturnPieces(RE::FormID a_follower, const std::vector<Item>& a_items, bool a_pastBound, std::unordered_set<RE::FormID>& a_sent) {
            const bool storing = StoreInFlight();
            auto* chest = Chest();
            const InvSnap::View held = chest ? ChestIfAtRisk(a_items) : InvSnap::View{};
            auto* who   = RE::TESForm::LookupByID<RE::Actor>(a_follower);
            RE::TESObjectREFR* dest = who ? static_cast<RE::TESObjectREFR*>(who) : static_cast<RE::TESObjectREFR*>(RE::PlayerCharacter::GetSingleton());
            std::vector<RE::FormID> gone;
            bool waiting = false;
            for (const auto& i : a_items) {
                auto* obj = RE::TESForm::LookupByID<RE::TESBoundObject>(i.base);
                if (!chest || !dest || !obj) {
                    spdlog::warn("[storage] {:08X}: roster removal -- piece {:08X} NOT returned ({}); it stays in the MFO chest untracked", a_follower,
                                 i.base, !chest ? "no chest" : !dest ? "no destination" : "its form no longer resolves");
                    gone.push_back(i.base);
                    continue;
                }
                Rules::Standing st = StandingOf(obj, held);
                const bool moving = st == Rules::Standing::Gone && storing;
                if (moving) st = Rules::Standing::Unknown;
                if (Rules::RemovalStep(false, st, a_pastBound) == Rules::Removal::Wait) { waiting = true; continue; }
                RE::TESBoundObject* plain = nullptr;
                const auto pick = st == Rules::Standing::Gone ? ConvertedTo(a_follower, obj, held, plain, &a_sent) : Rules::Pick::None;
                const auto how = Rules::DecideReturn(st, pick);
                if (how == Rules::Return::KeepRecord) {
                    spdlog::warn("[storage] {:08X}: roster removal -- '{}' NOT returned: {}. Nothing was moved; the record is kept", a_follower,
                                 NameOf(obj), moving                            ? "a store into the MFO chest was still in flight"
                                              : st == Rules::Standing::Unknown  ? "the MFO chest could not be read"
                                              : pick == Rules::Pick::None       ? "it is not in the MFO chest and no plain form of it lies there"
                                                                                : "which plain piece in the MFO chest is his cannot be told");
                    continue;
                }
                if (how == Rules::Return::Converted) obj = plain;
                const bool ok = Papyrus::DispatchMoveItem(chest, obj, 1, dest);
                spdlog::info("[storage] {:08X}: roster removal -- '{}' from the MFO chest to {} ({})", a_follower, NameOf(obj), who ? "him" : "the player",
                             ok ? "dispatched" : "dispatch FAILED (VM / handle / binding); it stays in the chest untracked");
                gone.push_back(i.base);
                a_sent.insert(obj->GetFormID());
            }
            std::scoped_lock lk(g_mx);
            for (const RE::FormID b : gone) DropEntry(a_follower, b);
            return waiting;
        }

#ifdef MFO_DEV_SELFTEST
        struct DevRT {
            RE::FormID        base = 0;
            int               phase = 0;   // 0 wait for the fixture copy, 1 store hop, 2 retrieval hop, 3 done
            std::int32_t      before = 0;
            Clock::time_point deadline{};
            Clock::time_point firstStep{};   // the first Tick step of the armed trip (out.steps / out.spanSec)
            DevRoundTrip      out;
        };
        std::unordered_map<RE::FormID, DevRT> g_devRT;   // under g_mx

        // One step of the armed round trip (WORKER, from Tick). The moves are the live road's (Papyrus::DispatchMoveItem, each hop
        // confirmed from his count), so a PASS proves both directions through the MFO chest, receiver binding included.
        void DevStepRoundTrip(RE::Actor* a_follower, Clock::time_point a_now) {
            const RE::FormID fid = a_follower->GetFormID();
            DevRT rt;
            {
                std::scoped_lock lk(g_mx);
                const auto it = g_devRT.find(fid);
                if (it == g_devRT.end() || it->second.out.done) return;
                rt = it->second;
            }
            if (rt.out.steps++ == 0) rt.firstStep = a_now;   // Tick reached the armed trip (the test tells a starved Tick from a broken trip)
            rt.out.spanSec = std::chrono::duration<double>(a_now - rt.firstStep).count();
            auto* obj   = RE::TESForm::LookupByID<RE::TESBoundObject>(rt.base);
            auto* chest = Chest();
            const std::int32_t c = CountOf(a_follower, obj);
            auto finish = [&](bool a_ok, std::string a_ev) { rt.phase = 3; rt.out.done = true; rt.out.ok = a_ok; rt.out.evidence = std::move(a_ev); };
            if (!obj || !chest) finish(false, !chest ? "the MFO storage chest (MFO.esp 0x919) did not resolve" : "the fixture base does not resolve");
            else if (rt.phase == 0) {
                if (rt.deadline.time_since_epoch().count() == 0) rt.deadline = a_now + std::chrono::seconds(20);
                if (c >= 1) {
                    if (DispatchIntoChest(a_follower, obj, chest)) { rt.phase = 1; rt.before = c; rt.deadline = a_now + kConfirmWindow; }
                    else finish(false, "the store hop (him -> MFO chest) could not be dispatched");
                } else if (a_now > rt.deadline) finish(false, "the fixture copy never reached his pack");
            } else if (rt.phase == 1) {
                if (c < rt.before) {
                    if (Papyrus::DispatchMoveItem(chest, obj, 1, a_follower)) { rt.phase = 2; rt.before = c; rt.deadline = a_now + kConfirmWindow; }
                    else finish(false, std::format("stored (his count {} -> {}), but the retrieval hop FROM the MFO chest could not be "
                                                   "dispatched (the receiver binding, review F1)", rt.before, c));
                } else if (a_now > rt.deadline) finish(false, std::format("the store hop did not land in 30 s (his count stays {})", c));
            } else if (rt.phase == 2) {
                if (c > rt.before) finish(true, std::format("round trip through the MFO chest {:08X}: stored (his count fell), retrieved "
                                                            "(his count {} -> {}), both by Papyrus RemoveItem", chest->GetFormID(), rt.before, c));
                else if (a_now > rt.deadline)
                    finish(false, std::format("the retrieval hop from the MFO chest did not land in 30 s (his count stays {})", c));
            }
            rt.out.phase = rt.phase;
            if (rt.out.done)
                spdlog::info("[storage] DEV round trip {:08X}: {} -- {}", fid, rt.out.ok ? "PASS" : "FAIL", rt.out.evidence);
            std::scoped_lock lk(g_mx);
            if (auto it = g_devRT.find(fid); it != g_devRT.end()) it->second = rt;
        }
#endif
    }

    // ── the pure decision ───────────────────────────────────────────────────────────────────────────────────────────
    const char* BucketName(Bucket a_b) {
        static constexpr const char* kNames[] = { "none", "dagger", "one-hander", "two-hander", "bow", "crossbow", "staff", "shield",
                                                  "rated helmet", "rated body", "rated gauntlets", "rated boots",
                                                  "clothing head", "clothing body", "clothing hands", "clothing feet" };
        const auto i = static_cast<std::size_t>(a_b);
        return i < std::size(kNames) ? kNames[i] : "?";
    }

    std::uint8_t KindOf(Classes::Id a_class, bool a_robes) {
        return (a_robes && Classes::Get(a_class).line == Classes::Line::Mage) ? Kind::kClothing : Kind::kRated;
    }

    Plan PlannedFor(std::uint8_t a_equipped, Classes::Mask a_mastered, bool a_robes) {
        Plan p;
        if (a_equipped >= Classes::kClassCount) return p;
        const auto eqId = static_cast<Classes::Id>(a_equipped);
        const auto root = Classes::Get(eqId).rootT1;
        // "future in line": every class reachable from the equipped one through parentMask (a child names its parent in its unlock
        // rule), staying on the same T1 root (his own tree line).
        Classes::Mask ahead = 0, frontier = Classes::Bit(eqId);
        for (int guard = 0; frontier && guard < 8; ++guard) {
            Classes::Mask next = 0;
            for (std::size_t c = 0; c < Classes::kClassCount; ++c) {
                const auto id = static_cast<Classes::Id>(c);
                const auto& d = Classes::Get(id);
                const auto bit = Classes::Bit(id);
                if ((ahead | Classes::Bit(eqId)) & bit) continue;
                if (root == 0 || d.rootT1 != root || !(d.parentMask & frontier)) continue;
                next |= bit;
            }
            ahead |= next;
            frontier = next;
        }
        p.classes = (a_mastered | ahead) & ~Classes::Bit(eqId);
        for (std::size_t c = 0; c < Classes::kClassCount; ++c) {
            const auto id = static_cast<Classes::Id>(c);
            if (!(p.classes & Classes::Bit(id))) continue;
            const auto& d = Classes::Get(id);
            if (!(d.weapons & Classes::Weapon::kUnrestricted)) p.weapons |= d.weapons;
            if (d.rootT1 != 0) p.kinds |= KindOf(id, a_robes);
        }
        return p;
    }

    bool PlannedOffClass(const StoreInput& a, const char** a_whyOut) {
        const char* why = nullptr;
        const bool weaponish = a.armorKind == 0;
        if (!a.classesOn)                          why = "classes off (no storing)";
        else if (a.bucket == Bucket::None)         why = "not a stored kind";
        else if (weaponish && a.classBit == 0)     why = "not a stored kind";
        else if (weaponish ? (a.currentSet == 0 || (a.classBit & a.currentSet)) : (a.armorKind == a.currentKind))
                                                   why = "in his class now";
        else if (weaponish ? !(a.classBit & a.plan.weapons) : !(a.armorKind & a.plan.kinds))
                                                   why = "no mastered or future class of his uses it";
        if (a_whyOut) *a_whyOut = why ? why : "";
        return why == nullptr;
    }

    StoreOutput DecideStore(const StoreInput& a) {
        StoreOutput o;
        o.useValue  = Pricing::Apply(a.value, a.buyMult);
        o.saleValue = Pricing::Apply(a.value, a.sellMult);
        if (!PlannedOffClass(a, &o.why)) return o;
        if (!a.storageReady) { o.why = "no MFO storage chest (MFO.esp out of date?)"; return o; }
        if (!(a.rank > a.bestOtherRank || (a.rank == a.bestOtherRank && !a.tieLoses))) {
            o.why = "a better one of its kind is carried or stored"; return o;
        }
        if (!a.singleCopy) { o.why = "he carries more than one copy (a store could not be told from a sale)"; return o; }
        if (!(o.useValue > o.saleValue && o.useValue - o.saleValue >= a.minMargin)) {
            o.why = "selling now beats buying it back later"; return o;
        }
        o.verdict = Verdict::Store;
        o.why = "planned, top of its kind, worth keeping";
        return o;
    }

    bool DecideRetrieve(const RetrieveInput& a, const char** a_whyOut) {
        const char* why = "";
        bool ok = false;
        const bool weaponish = a.armorKind == 0;
        if (a.bucket == Bucket::None)                                          why = "not a stored kind";
        else if (weaponish ? !(a.currentSet == 0 || (a.classBit & a.currentSet)) : (a.armorKind != a.currentKind))
                                                                               why = "not his class now";
        else if (!a.saleKeeps)                                                 why = "the sale path would not keep it (not better than what he carries)";
        else { ok = true; why = a.classChanged ? "class change" : "better than what he carries"; }
        if (a_whyOut) *a_whyOut = why;
        return ok;
    }

    // ── live seats ───────────────────────────────────────────────────────────────────────────────────────────────
    bool Enabled() {
        if (!Config::g_offClassStorage.load()) return false;
        if (!Chest()) {
            if (!g_chestMissingLogged) {   // worker-serial
                g_chestMissingLogged = true;
                spdlog::error("[storage] the MFO storage chest (MFO.esp 0x919 MFO_StorageChestRef) did not resolve -- off-class storage is OFF "
                              "(install the MFO.esp that ships with this DLL)");
            }
            return false;
        }
        return true;
    }

    std::int32_t HoldFromSale(RE::Actor* a_follower, const FollowerState& a_state, RE::TESBoundObject* a_obj,
                              const InvSnap::Entry* a_entry, std::int32_t a_count, std::int32_t a_value) {
        // CHEAP CHECKS FIRST (review F7): no inventory walk, no roles, no price until the piece is a planned off-class one.
        if (!a_follower || !a_obj || a_count <= 0 || !Enabled()) return 0;
        if (a_entry && a_entry->IsWorn()) return 0;   // a worn force-sell row: storage never takes anything off him
        const RE::FormID fid  = a_follower->GetFormID();
        const RE::FormID base = a_obj->GetFormID();
        if (!Followers::IsPersistableID(base)) return 0;   // a runtime (0xFF) form could never be saved (#9)
        const Piece pc = Classify(a_obj);
        if (pc.bucket == Bucket::None) return 0;
        if (pc.armor && Config::g_dollsMode.load()) return 0;   // the player dresses him (dolls mode): his apparel is not ours
        std::vector<Item> mine;
        {
            std::scoped_lock lk(g_mx);
            if (const auto it = g_ops.find(fid); it != g_ops.end())
                for (const auto& op : it->second)
                    if (op.base == base) return 1;   // a move of it is in flight: never sell it from under the move
            if (const auto it = g_blocked.find(fid); it != g_blocked.end() && it->second.count(base)) return 0;
            if (const auto it = g_table.stored.find(fid); it != g_table.stored.end()) mine = it->second;
        }
        const auto now = Clock::now();
        // Beside MEO a recorded piece may be gone from the chest (converted there): it does not count as stored. Read from the chest
        // every scan, so this is right after a load too.
        const InvSnap::View inChest = ChestIfAtRisk(mine);
        std::vector<Item> there;      // his entries whose piece is in the chest
        bool unread = false;          // an entry of this kind cannot be checked yet
        auto holdUnread = [&] {
            if (DecisionLogDue(fid, base, now))
                spdlog::info("[storage] {:08X} '{}': '{}' not sold this scan -- the MFO chest is not read yet, so whether a stored {} is "
                             "still there is unknown", fid, NameOf(a_follower), NameOf(a_obj), BucketName(pc.bucket));
            return a_count;
        };
        for (const auto& i : mine) {
            auto* o = RE::TESForm::LookupByID<RE::TESBoundObject>(i.base);
            const Rules::Standing st = StandingOf(o, inChest);
            // Review F8: a copy of this base is stored already -- never a second entry of one base (and never replace it: the
            // stored copy would be orphaned in the chest). This copy sells as today.
            if (i.base == base) {
                switch (Rules::SameBaseRecorded(st)) {
                    case Rules::SameBase::Sell:
                        if (DecisionLogDue(fid, base, now))
                            spdlog::info("[storage] {:08X} '{}': '{}' sells -- a copy of it is already stored", fid, NameOf(a_follower), NameOf(a_obj));
                        return 0;
                    case Rules::SameBase::HoldAll: return holdUnread();
                    case Rules::SameBase::Judge: break;   // never stored again: MEO would convert it (MayGoIntoChest)
                }
            }
            if (st == Rules::Standing::Stored) there.push_back(i);
            else if (st == Rules::Standing::Unknown && Classify(o).bucket == pc.bucket) unread = true;
        }

        StoreInput in;
        in.bucket = pc.bucket; in.classBit = pc.armor ? 0 : pc.classBit; in.armorKind = pc.armor ? pc.kind : 0;
        const std::uint8_t eq = Classes::Active() ? Classes::GetEquipped(fid) : Classes::kNoClass;
        in.classesOn = eq < Classes::kClassCount;
        if (in.classesOn) {
            in.currentSet  = ClassSet(fid);
            in.currentKind = KindOf(static_cast<Classes::Id>(eq), Robes());
            in.plan        = PlannedFor(eq, Classes::GetMastered(fid), Robes());
        }
        if (!PlannedOffClass(in)) return 0;   // the common case: in his class, or no planned class uses it -- sells, nothing read
        if (unread) return holdUnread();

        in.storageReady = Chest() != nullptr;
        in.singleCopy = Rules::SingleEnough(a_count, MayGoIntoChest(a_obj));
        in.value = a_value;
        in.minMargin = Config::g_errandMinSellGold.load();

        const WeaponRoles roles = ComputeWeaponRoles(a_follower, a_state);
        const ArmorPref   pref  = ArmorPrefFor(a_follower);
        in.rank = StoreRank(roles, pref, a_obj, pc);
        std::int32_t bestOtherValue = -1; RE::FormID bestOtherId = 0;
        auto consider = [&](RE::TESBoundObject* o) {
            if (!o || o == a_obj) return;
            const Piece op = Classify(o);
            if (op.bucket != pc.bucket) return;
            const float r = StoreRank(roles, pref, o, op);
            const std::int32_t v = std::max<std::int32_t>(o->GetGoldValue(), 0);
            if (r > in.bestOtherRank || (r == in.bestOtherRank && (v > bestOtherValue || (v == bestOtherValue && o->GetFormID() < bestOtherId)))) {
                in.bestOtherRank = r; bestOtherValue = v; bestOtherId = o->GetFormID();
            }
        };
        for (auto& [o, data] : InvSnap::Items(a_follower))
            if (o && (o->IsWeapon() || o->IsArmor()) && data.first > 0) consider(o);
        for (const auto& i : there) consider(RE::TESForm::LookupByID<RE::TESBoundObject>(i.base));
        if (bestOtherId && in.rank == in.bestOtherRank) {
            const std::int32_t myV = std::max<std::int32_t>(a_value, 0);
            in.tieLoses = bestOtherValue > myV || (bestOtherValue == myV && bestOtherId < base);
        }
        const auto quote = Pricing::Resolve(a_follower->GetHandle(), RE::ActorHandle{}, 0);
        in.buyMult = quote.buy; in.sellMult = quote.sell;
        if (!quote.modelOn && !g_marginOffLogged) {
            g_marginOffLogged = true;   // worker-serial
            spdlog::info("[storage] the barter model is off (bSpeechPricing 0 or a GMST unreadable): buying back costs what selling "
                         "pays, so nothing is worth storing and every off-class piece sells");
        }
        const StoreOutput out = DecideStore(in);
        const bool logIt = DecisionLogDue(fid, base, now);
        if (out.verdict == Verdict::Store && !MayGoIntoChest(a_obj)) {
            // Worth keeping, but the chest would ruin it: he carries it. Held from this sale, no want entry, so no move is tried.
            const std::int32_t keep =
                Rules::HeldOfRefused(a_count, Rules::CopiesMayDiffer(a_entry != nullptr, a_entry ? a_entry->copies.size() : 0));
            bool first = false;
            {
                std::scoped_lock lk(g_mx);
                if (auto it = g_wants.find(fid); it != g_wants.end()) it->second.erase(base);
                first = g_keptSaid.insert(Key(fid, base)).second;
            }
            if (first)
                spdlog::info("[storage] {:08X} '{}': '{}' ({}) stays in his pack, not sold ({} of {} held) -- MEO would convert this enchanted "
                             "base in the MFO chest", fid, NameOf(a_follower), NameOf(a_obj), BucketName(pc.bucket), keep, a_count);
            return keep;
        }
        if (out.verdict == Verdict::Store) {
            {
                std::scoped_lock lk(g_mx);
                g_wants[fid].insert(base);
            }
            if (logIt)
                spdlog::info("[storage] {:08X} '{}': HOLD '{}' ({}) for the MFO chest -- planned for classes {:X}, top of its kind (rank {:.1f} vs "
                             "{:.1f}), use {}g vs sale {}g (margin {}g >= {}g, a placeholder)",
                             fid, NameOf(a_follower), NameOf(a_obj), BucketName(pc.bucket), in.plan.classes, in.rank, in.bestOtherRank,
                             out.useValue, out.saleValue, out.useValue - out.saleValue, in.minMargin);
            return 1;
        }
        {
            std::scoped_lock lk(g_mx);
            if (auto it = g_wants.find(fid); it != g_wants.end()) it->second.erase(base);
        }
        if (logIt)
            spdlog::info("[storage] {:08X} '{}': '{}' ({}) sells -- {} (use {}g vs sale {}g)", fid, NameOf(a_follower), NameOf(a_obj),
                         BucketName(pc.bucket), out.why, out.useValue, out.saleValue);
        return 0;
    }

    void Tick(RE::Actor* a_follower, const FollowerState& a_state, Clock::time_point a_now) {
        if (!a_follower || !a_follower->Is3DLoaded()) return;
        if (!InvSnap::Ready(a_follower)) return;   // INVARIANTS #84: a move is confirmed from HIS count, so never on an unread pack (never inside a tick for a party member: the tick gate)
        const RE::FormID fid = a_follower->GetFormID();
        {
            std::scoped_lock lk(g_mx);
            auto& n = g_nextTick[fid];
            if (n.time_since_epoch().count() != 0 && a_now < n) return;
            n = a_now + kTickEvery;
        }
        if (APMFBridge::InCombat(a_follower)) return;
#ifdef MFO_DEV_SELFTEST
        DevStepRoundTrip(a_follower, a_now);
#endif
        if (!Enabled()) return;
        auto* chest = Chest();
        (void)ChestIfAtRisk(StoredOf(fid));   // beside MEO: keep the chest's snapshot asked for, so the sale loop can read it

        const std::uint8_t eq = Classes::Active() ? Classes::GetEquipped(fid) : Classes::kNoClass;
        bool classChanged = false;
        {
            std::scoped_lock lk(g_mx);
            auto [it, fresh] = g_lastClass.try_emplace(fid, eq);
            if (!fresh && it->second != eq) { classChanged = true; it->second = eq; }
            // 0. A LOAD'S FLAGS BECOME OPS (review F4): an entry saved mid-move gets a settle op with a FRESH window, started on
            //    this, his first loaded tick (never judged on the first pass). Once per follower per session.
            const bool fresh0 = g_settled.insert(fid).second;
            if (fresh0)
                if (const auto st = g_table.stored.find(fid); st != g_table.stored.end())
                    for (const auto& i : st->second)
                        if (i.flags) g_ops[fid].push_back(Op{ (i.flags & Item::kRetrieving) ? OpKind::SettleRetrieve : OpKind::SettleStore,
                                                              i.base, 0, a_now + kConfirmWindow });
            // 0b. g_evict is memory-only: rebuild it from the loaded table, else a superseded piece becomes an ordinary entry and
            //     stays in the chest. Per bucket with more than one settled entry (flags 0), mark all but the LAST pushed (the stored
            //     sequence only rises in rank). Same once-per-session gate; form lookups only under g_mx (as ReleaseSameBucket).
            if (fresh0)
                if (const auto st = g_table.stored.find(fid); st != g_table.stored.end()) {
                    std::unordered_map<std::uint8_t, RE::FormID> last;
                    std::vector<std::pair<RE::FormID, Bucket>> settled;
                    for (const auto& i : st->second) {
                        if (i.flags) continue;
                        auto* o = RE::TESForm::LookupByID<RE::TESBoundObject>(i.base);
                        if (!o) continue;
                        const Bucket b = Classify(o).bucket;
                        if (b == Bucket::None) continue;
                        last[static_cast<std::uint8_t>(b)] = i.base;
                        settled.emplace_back(i.base, b);
                    }
                    for (const auto& [base, b] : settled) {
                        if (last[static_cast<std::uint8_t>(b)] == base) continue;
                        if (!g_evict[fid].insert(base).second) continue;
                        spdlog::info("[storage] {:08X}: {:08X} superseded after load (a later {} entry is stored) -- it comes back to him from the MFO chest",
                                     fid, base, BucketName(b));
                    }
                }
        }

        const bool menu = InventoryMenuOpen();
        std::vector<Op> ops;
        {
            std::scoped_lock lk(g_mx);
            if (const auto it = g_ops.find(fid); it != g_ops.end()) ops = it->second;
        }
        std::vector<Op> keepOps;
        const auto secs = std::chrono::duration_cast<std::chrono::seconds>(kConfirmWindow).count();

        // 1. CONFIRM in-flight moves from HIS count (the only count read: never the shared chest's). While the player has an
        //    inventory menu open nothing is confirmed (his count may be the player's doing) and no window runs out (review F5).
        for (auto op : ops) {
            if (menu) { op.deadline = std::max(op.deadline, a_now + kMenuHold); keepOps.push_back(op); continue; }
            auto* obj = RE::TESForm::LookupByID<RE::TESBoundObject>(op.base);
            const std::int32_t c = CountOf(a_follower, obj);
            const bool timedOut = a_now > op.deadline;
            std::scoped_lock lk(g_mx);
            switch (op.kind) {
                case OpKind::Store:
                    if (c < op.before) {
                        auto& v = g_table.stored[fid];
                        v.push_back(Item{ op.base, 1, 0 });
                        ReleaseSameBucket(v, op.base, fid);
                        if (auto w = g_wants.find(fid); w != g_wants.end()) w->second.erase(op.base);
                        spdlog::info("[storage] {:08X} '{}': STORED '{}' in the MFO chest (verified: it left his pack)", fid, NameOf(a_follower), NameOf(obj));
                    } else if (timedOut) {
                        g_blocked[fid].insert(op.base);
                        if (auto w = g_wants.find(fid); w != g_wants.end()) w->second.erase(op.base);
                        spdlog::warn("[storage] {:08X}: '{}' did NOT leave his pack within {} s -- not recorded, no more storing of it this "
                                     "session (it sells as before)", fid, NameOf(obj), secs);
                    } else keepOps.push_back(op);
                    break;
                case OpKind::Retrieve:
                    if (c > op.before) {
                        g_miss.erase(Key(fid, op.base));
                        DropEntry(fid, op.base);
                        spdlog::info("[storage] {:08X} '{}': RETRIEVED '{}' from the MFO chest", fid, NameOf(a_follower), NameOf(obj));
                    } else if (timedOut) {
                        auto& m = g_miss[Key(fid, op.base)];
                        ++m.misses;
                        if (m.misses >= kMaxRetrieveMisses) {
                            DropEntry(fid, op.base);
                            g_miss.erase(Key(fid, op.base));
                            spdlog::warn("[storage] {:08X}: '{}' did not arrive from the MFO chest ({} tries) -- it is no longer in the chest; "
                                         "entry dropped", fid, NameOf(obj), kMaxRetrieveMisses);
                        } else {
                            m.retryAt = a_now + kRetrieveBackoff;
                            spdlog::warn("[storage] {:08X}: '{}' did not arrive from the MFO chest within {} s (try {}/{}) -- retry in 5 min",
                                         fid, NameOf(obj), secs, m.misses, kMaxRetrieveMisses);
                        }
                    } else keepOps.push_back(op);
                    break;
                case OpKind::SettleStore: {
                    auto st = g_table.stored.find(fid);
                    if (st == g_table.stored.end()) break;   // gone meanwhile
                    auto it = std::find_if(st->second.begin(), st->second.end(), [&](const Item& e) { return e.base == op.base; });
                    if (it == st->second.end()) break;
                    if (c == 0) {
                        it->flags &= static_cast<std::uint8_t>(~Item::kUnverified);
                        spdlog::info("[storage] {:08X}: store of '{}' (in flight at the save) CONFIRMED -- he no longer carries it", fid, NameOf(obj));
                        ReleaseSameBucket(st->second, op.base, fid);
                    } else if (timedOut) {
                        spdlog::warn("[storage] {:08X}: store of '{}' (in flight at the save) NOT confirmed within {} s -- he still carries {}; entry "
                                     "dropped", fid, NameOf(obj), secs, c);
                        DropEntry(fid, op.base);
                    } else keepOps.push_back(op);
                    break;
                }
                case OpKind::SettleRetrieve: {
                    auto st = g_table.stored.find(fid);
                    if (st == g_table.stored.end()) break;
                    auto it = std::find_if(st->second.begin(), st->second.end(), [&](const Item& e) { return e.base == op.base; });
                    if (it == st->second.end()) break;
                    if (c >= 1) {
                        spdlog::info("[storage] {:08X}: RETRIEVED '{}' (the move was in flight at the save; he carries it now)", fid, NameOf(obj));
                        DropEntry(fid, op.base);
                    } else if (timedOut) {
                        it->flags &= static_cast<std::uint8_t>(~Item::kRetrieving);   // still in the chest: an ordinary entry again
                        spdlog::info("[storage] {:08X}: the retrieval of '{}' in flight at the save did not land -- it stays stored", fid, NameOf(obj));
                    } else keepOps.push_back(op);
                    break;
                }
            }
        }

        // 2. DISPATCH wanted stores (the sale path held them). Never while a menu is open.
        std::vector<RE::FormID> wants;
        if (!menu) {
            std::scoped_lock lk(g_mx);
            if (const auto it = g_wants.find(fid); it != g_wants.end())
                for (const RE::FormID b : it->second)
                    if (std::none_of(keepOps.begin(), keepOps.end(), [&](const Op& o) { return o.base == b; })) wants.push_back(b);
        }
        for (const RE::FormID b : wants) {
            auto* obj = RE::TESForm::LookupByID<RE::TESBoundObject>(b);
            const std::int32_t c = CountOf(a_follower, obj);
            const char* drop = nullptr;
            if (c != 1)                          drop = c == 0 ? "he no longer carries it" : "he carries more than one copy now";
            else if (IsWornNow(a_follower, obj)) drop = "he wears it now";
            if (drop) {
                std::scoped_lock lk(g_mx);
                if (auto w = g_wants.find(fid); w != g_wants.end()) w->second.erase(b);
                spdlog::info("[storage] {:08X}: '{}' not stored -- {}", fid, NameOf(obj), drop);
                continue;
            }
            if (DispatchIntoChest(a_follower, obj, chest)) {
                keepOps.push_back(Op{ OpKind::Store, b, c, a_now + kConfirmWindow });
            } else {
                std::scoped_lock lk(g_mx);
                if (auto w = g_wants.find(fid); w != g_wants.end()) w->second.erase(b);
                g_blocked[fid].insert(b);
                spdlog::warn("[storage] {:08X}: the move of '{}' to the MFO chest could not be dispatched (VM / handle / binding) -- not stored, "
                             "no more tries this session (it sells as before)", fid, NameOf(obj));
            }
        }

        // 3. RETRIEVE one piece per pass (own cadence), never while a menu is open or another move of his is in flight.
        bool due = false;
        if (!menu && keepOps.empty()) {
            std::scoped_lock lk(g_mx);
            auto& n = g_nextRetrieve[fid];
            if (n.time_since_epoch().count() == 0 || a_now >= n) { due = true; n = a_now + kRetrieveEvery; }
        }
        if (due) {
            std::vector<Item> items;
            {
                std::scoped_lock lk(g_mx);
                if (const auto it = g_table.stored.find(fid); it != g_table.stored.end()) items = it->second;
            }
            const std::uint16_t curSet  = ClassSet(fid);
            const std::uint8_t  curKind = items.empty() ? 0 : CurrentKind(a_follower, a_state, eq);
            std::unordered_set<RE::FormID> evict;
            {
                std::scoped_lock lk(g_mx);
                if (const auto e = g_evict.find(fid); e != g_evict.end()) evict = e->second;
            }
            for (const auto& i : items) {
                if (i.flags) continue;
                {
                    std::scoped_lock lk(g_mx);
                    if (const auto m = g_miss.find(Key(fid, i.base)); m != g_miss.end() && a_now < m->second.retryAt) continue;
                }
                auto* obj = RE::TESForm::LookupByID<RE::TESBoundObject>(i.base);
                if (!obj) {
                    std::scoped_lock lk(g_mx);
                    DropEntry(fid, i.base);
                    spdlog::warn("[storage] {:08X}: entry {:08X} dropped -- its form no longer resolves", fid, i.base);
                    continue;
                }
                if (CountOf(a_follower, obj) != 0) continue;   // a copy in his pack would make the confirm ambiguous
                const Piece pc = Classify(obj);
                const bool superseded = evict.count(i.base) != 0;   // a better piece of its bucket is stored: back to him, the sale path judges
                RetrieveInput r;
                r.bucket = pc.bucket; r.classBit = pc.armor ? 0 : pc.classBit; r.armorKind = pc.armor ? pc.kind : 0;
                r.currentSet = curSet; r.currentKind = curKind; r.classChanged = classChanged;
                // The cheap class half first; the keep set only for a piece that fits his class now.
                const bool fits = r.armorKind == 0 ? (curSet == 0 || (r.classBit & curSet)) : (r.armorKind == curKind);
                if (!superseded && (!fits || r.bucket == Bucket::None)) continue;
                // Review F2: the SALE PATH's own verdict, as if he carried it: the keep set with this piece added plus the sell loop's
                // gates (Economy.cpp SaleKeepsUnworn). A piece it would not keep is never brought back to be sold.
                const char* why = "";
                if (superseded) why = "superseded by a better stored piece";
                else {
                    const KeepSet       ks    = ComputeKeepSet(a_follower, a_state, obj);
                    const SaleKeepGates gates = BuildSaleKeepGates(a_follower, a_state);
                    r.saleKeeps = SaleKeepsUnworn(ks, gates, obj);
                    if (!DecideRetrieve(r, &why)) continue;
                }
                // Beside MEO only: an entry stored before this version may name a base MEO has since converted in the chest. Look in
                // the chest before asking for it ("not yet" = next pass).
                RE::FormID          entry = i.base;
                RE::TESBoundObject* lost = nullptr;   // the recorded base, when what lies there is its converted form
                if (!MayGoIntoChest(obj)) {
                    const auto held = InvSnap::Items(chest);
                    const Rules::Standing st = StandingOf(obj, held);
                    if (st == Rules::Standing::Unknown) break;
                    if (st == Rules::Standing::Gone) {
                        if (StoreInFlight()) continue;   // this one waits; the entries behind it are still looked at
                        RE::TESBoundObject* plain = nullptr;
                        const auto pick = ConvertedTo(fid, obj, held, plain);
                        if (!plain) {
                            std::scoped_lock lk(g_mx);
                            if (g_goneSaid.insert(Key(fid, i.base)).second)
                                spdlog::warn("[storage] {:08X} '{}': the stored '{}' is not in the MFO chest any more (MEO converts enchanted "
                                             "bases there) and {} -- left recorded, nothing handed out", fid, NameOf(a_follower), NameOf(obj),
                                             pick == Rules::Pick::None ? "no plain form of it lies there"
                                                                       : "which plain piece there is his cannot be told");
                            continue;
                        }
                        if (!Rules::MayRepoint(CountOf(a_follower, plain))) {
                            if (DecisionLogDue(fid, i.base, a_now))
                                spdlog::info("[storage] {:08X} '{}': '{}' from the MFO chest waits -- he already carries that base, so its arrival "
                                             "could not be told", fid, NameOf(a_follower), NameOf(plain));
                            continue;
                        }
                        entry = plain->GetFormID();
                        lost  = obj;
                        obj   = plain;
                    }
                }
                if (Papyrus::DispatchMoveItem(chest, obj, 1, a_follower)) {
                    if (lost) {
                        // His entry now names what really lies there (same record layout); the ordinary confirm follows.
                        std::scoped_lock lk(g_mx);
                        if (auto st = g_table.stored.find(fid); st != g_table.stored.end())
                            for (auto& e : st->second)
                                if (e.base == i.base) e.base = entry;
                        if (auto e = g_evict.find(fid); e != g_evict.end() && e->second.erase(i.base)) e->second.insert(entry);
                        spdlog::info("[storage] {:08X} '{}': the stored '{}' is not in the MFO chest; MEO turned it into '{}' there, which "
                                     "is his now", fid, NameOf(a_follower), NameOf(lost), NameOf(obj));
                    }
                    keepOps.push_back(Op{ OpKind::Retrieve, entry, 0, a_now + kConfirmWindow });
                    spdlog::info("[storage] {:08X} '{}': RETRIEVE '{}' from the MFO chest -- {}", fid, NameOf(a_follower), NameOf(obj), why);
                } else {
                    // Review F1: a dispatch failure is a miss with the same backoff (never a WARN every 5 s), counted toward nothing:
                    // the piece is still in the chest, so the entry stays.
                    std::scoped_lock lk(g_mx);
                    g_miss[Key(fid, i.base)].retryAt = a_now + kRetrieveBackoff;
                    spdlog::warn("[storage] {:08X}: the retrieval of '{}' from the MFO chest could not be dispatched (VM / handle / binding) -- "
                                 "retry in 5 min", fid, NameOf(obj));
                }
                break;
            }
        }

        std::scoped_lock lk(g_mx);
        if (keepOps.empty()) g_ops.erase(fid);
        else                 g_ops[fid] = std::move(keepOps);
    }

    bool IsStored(RE::FormID a_follower, RE::FormID a_base) {
        std::scoped_lock lk(g_mx);
        const auto it = g_table.stored.find(a_follower);
        if (it == g_table.stored.end()) return false;
        return std::any_of(it->second.begin(), it->second.end(), [&](const Item& i) { return i.base == a_base; });
    }

    std::vector<Item> StoredOf(RE::FormID a_follower) {
        std::scoped_lock lk(g_mx);
        const auto it = g_table.stored.find(a_follower);
        return it != g_table.stored.end() ? it->second : std::vector<Item>{};
    }

    void Forget(RE::FormID a_follower) {
        std::vector<Item> items;
        {
            std::scoped_lock lk(g_mx);
            if (const auto it = g_table.stored.find(a_follower); it != g_table.stored.end()) items = it->second;   // erased below
            // A store still in flight has no entry yet: its piece lands in the chest after this, so bring it back too.
            if (const auto o = g_ops.find(a_follower); o != g_ops.end())
                for (const auto& op : o->second)
                    if (op.kind == OpKind::Store) {
                        spdlog::warn("[storage] {:08X}: store in flight at roster removal -- {:08X} is sent back from the MFO chest", a_follower, op.base);
                        items.push_back(Item{ op.base, 1, 0 });
                    }
            g_wants.erase(a_follower);
            g_evict.erase(a_follower);
            g_blocked.erase(a_follower);
            g_lastClass.erase(a_follower);
            g_settled.erase(a_follower);   // a kept entry saved mid-move is settled if he rejoins
            g_returns.erase(a_follower);
        }
        if (items.empty()) { std::scoped_lock lk(g_mx); g_ops.erase(a_follower); return; }
        // His pieces must not stay in the chest untracked (the player cannot reach it): send each back to him if he still resolves,
        // else to the player. No confirm tracking after this (the entry is gone); the dispatch result is logged. Beside MEO a
        // recorded piece may have been converted in the chest, so the chest has to be read first: that piece waits (SettleRemovals).
        bool mayQueue = false;
        {
            std::scoped_lock lk(g_mx);
            mayQueue = Rules::MayQueueReturn(g_returns.size());
        }
        std::unordered_set<RE::FormID> sent;
        const bool waiting = ReturnPieces(a_follower, items, !mayQueue, sent);
        std::scoped_lock lk(g_mx);
        g_ops.erase(a_follower);
        if (waiting) {
            g_returns[a_follower] = PendingReturn{ Clock::now() + kReturnWindow, std::move(sent) };
            spdlog::info("[storage] {:08X}: roster removal -- stored piece(s) wait for the MFO chest to be read (up to {} s of play); a save "
                         "made now keeps them recorded, and they stay his stored pieces", a_follower,
                         std::chrono::duration_cast<std::chrono::seconds>(kReturnWindow).count());
        }
    }

    void SettleRemovals() {
        std::vector<RE::FormID> pending;
        {
            std::scoped_lock lk(g_mx);
            for (const auto& [f, r] : g_returns) pending.push_back(f);
        }
        if (pending.empty()) return;
        const auto now    = Clock::now();
        const bool onHold = InvSnap::Now().paused || InventoryMenuOpen();
        for (const RE::FormID fid : pending) {
            if (Rules::RemovalStep(Followers::IsTracked(fid), Rules::Standing::Unknown, false) == Rules::Removal::Cancel) {
                std::scoped_lock lk(g_mx);
                g_returns.erase(fid);
                spdlog::info("[storage] {:08X}: back in the party before his stored pieces were returned -- nothing moved, they stay his "
                             "stored pieces", fid);
                continue;
            }
            PendingReturn r;
            {
                std::scoped_lock lk(g_mx);
                r = g_returns[fid];
            }
            if (onHold) r.deadline = std::max(r.deadline, now + kMenuHold);
            const bool waiting = ReturnPieces(fid, StoredOf(fid), now > r.deadline, r.sent);
            std::scoped_lock lk(g_mx);
            if (waiting) g_returns[fid] = std::move(r);
            else         g_returns.erase(fid);
        }
    }

    void KeepChestRead(RE::FormID a_follower) {
        (void)ChestIfAtRisk(StoredOf(a_follower));
    }

    // ── the 'STOR' record ────────────────────────────────────────────────────────────────────────────────────────────
    void WriteBody(CoSaveBuffer& a_out, const Table& a_table, LoadStats* a_stats) {
        LoadStats st;
        WriteBodyT(a_out, a_table, a_stats ? *a_stats : st);
    }
    bool ReadBody(CoSaveBuffer& a_in, std::uint32_t a_version, Table& a_out, LoadStats& a_stats) {
        return ReadBodyT(a_in, a_version, a_out, a_stats);
    }

    void CoSave(SKSE::SerializationInterface* a_intfc) {
        // SNAPSHOT under the lock, write from the copy. A move in flight is written as its entry with a flag, so the load settles it
        // in a fresh window from his count: a store -> a new entry kUnverified; a retrieval -> kRetrieving. A settle op still running
        // keeps its flag.
        Table snap;
        {
            std::scoped_lock lk(g_mx);
            snap = g_table;
            for (const auto& [fid, ops] : g_ops)
                for (const auto& op : ops) {
                    auto& v = snap.stored[fid];
                    auto it = std::find_if(v.begin(), v.end(), [&](const Item& e) { return e.base == op.base; });
                    switch (op.kind) {
                        case OpKind::Store:
                            if (it == v.end()) v.push_back(Item{ op.base, 1, Item::kUnverified });
                            break;
                        case OpKind::Retrieve:
                            if (it != v.end()) it->flags |= Item::kRetrieving;
                            break;
                        case OpKind::SettleStore:
                        case OpKind::SettleRetrieve:
                            break;   // the entry still carries its own flag
                    }
                }
            std::erase_if(snap.stored, [](const auto& kv) { return kv.second.empty(); });
        }
        if (snap.stored.empty()) return;   // written ONLY when there is something to keep
        if (!a_intfc->OpenRecord(kRecStorage, kStorageVersion)) {
            spdlog::error("[cosave] OpenRecord('STOR') failed -- off-class storage NOT saved (the pieces stay in the MFO chest untracked)");
            return;
        }
        LoadStats st;
        WriteBodyT(*a_intfc, snap, st);
        std::size_t pieces = 0;
        for (const auto& [f, v] : snap.stored) pieces += v.size();
        spdlog::info("[cosave] saved {} stored piece(s) for {} follower(s), schema v{}{}", pieces, snap.stored.size(), kStorageVersion,
                     st.skippedRuntime ? std::format(" -- SKIPPED {} runtime (0xFF) id(s)", st.skippedRuntime) : std::string{});
    }

    void CoLoad(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version) {
        Table t;
        LoadStats st;
        const bool complete = ReadBodyT(*a_intfc, a_version, t, st);
        std::size_t pieces = 0, flagged = 0;
        for (const auto& [f, v] : t.stored)
            for (const auto& i : v) { ++pieces; if (i.flags) ++flagged; }
        const std::size_t followers = t.stored.size();
        {
            std::scoped_lock lk(g_mx);
            g_table = std::move(t);
        }
        spdlog::info("[cosave] loaded {} stored piece(s) for {} follower(s){}, {} in flight at the save (settled on each follower's first "
                     "loaded tick); dropped {} follower(s), {} piece(s), {} clamped field(s)",
                     pieces, followers, complete ? "" : " (record ABORTED, kept what was parsed)", flagged, st.droppedFollowers,
                     st.droppedItems, st.clampedFlags);
    }

    void ClearRecord() {
        std::scoped_lock lk(g_mx);
        g_table = Table{};
    }

    void ClearTransientState() {
        std::scoped_lock lk(g_mx);
        g_wants.clear();
        g_ops.clear();
        g_evict.clear();
        g_blocked.clear();
        g_miss.clear();
        g_nextTick.clear();
        g_nextRetrieve.clear();
        g_lastClass.clear();
        g_settled.clear();
        g_logNext.clear();
        g_keptSaid.clear();
        g_goneSaid.clear();
        g_returns.clear();   // a pending removal is session-only: its entries stay recorded
        g_marginOffLogged = false;
#ifdef MFO_DEV_SELFTEST
        g_devRT.clear();
#endif
    }

#ifdef MFO_DEV_SELFTEST
    void DevArmRoundTrip(RE::FormID a_follower, RE::FormID a_base) {
        std::scoped_lock lk(g_mx);
        DevRT rt;
        rt.base = a_base;
        rt.out.armed = true;
        g_devRT[a_follower] = rt;
        spdlog::info("[storage] DEV round trip ARMED for {:08X}: base {:08X} through the MFO chest", a_follower, a_base);
    }
    void DevDisarmRoundTrip(RE::FormID a_follower) {
        std::scoped_lock lk(g_mx);
        g_devRT.erase(a_follower);
    }
    DevRoundTrip DevReadRoundTrip(RE::FormID a_follower) {
        std::scoped_lock lk(g_mx);
        const auto it = g_devRT.find(a_follower);
        return it != g_devRT.end() ? it->second.out : DevRoundTrip{};
    }
#endif
}
