// logistics/TownPlan.cpp -- IAUS TOWN, the engine side (town redo T1, ClickUp 1dfcuabd3m2; plan Docs/research/2026-12/town-redo-plan.md 1.4 + 5.1).
//
// Town is IAUS for every managed follower, whatever his Sentient AI box says (marth 11-30): Town::IausOn reads bIausTown, bIausAvailable and
// mfoEnabled, never iausCombat. Under it the town BUY NEEDS come from his stock (the loot side's cached LootInv, the ONE stock reader) and his
// RESTOCK TARGET (iaus/TownNeed.h TownWants), not from the supply gambit rows (plan Q1 option A, refined by marth 2026-12-15: "IAUS targets based
// on usage/accrual since last restock"). The supply rows still drive LOOTING. bIausTown=0 leaves today's gambit-row loop (Economy.cpp) untouched.
//
// THE USAGE LEDGER (session only, NOT saved: no co-save change; a load starts every follower cold, the floor alone): every usageSampleSec of his
// service tick, his stock of each TownKind is compared with the last sample. A drop is USED (drunk, shot, handed over), a rise is ACCRUED (looted,
// given). Samples are not taken while he is on an errand (the trip's own buys are not accrual), and the baseline is re-taken when he is back. The
// window (what the target reads) restarts when a trip has happened this window and the player is no longer in a town: "since the last restock" is
// the last town visit with a trip, and the target stays steady for the live re-checks of that visit (PlanLiveNeeds, the missed-buy watch).
//
// THREADING: everything here runs on the pump's AddTask worker inside ServiceFollower (g_svc set), like the loot plan whose cache it reads. The
// ledger is worker-only, no lock; ClearTransientState runs from Upkeep.cpp's logistics reset with the worker drained (as the loot maps beside it).
#include "PCH.h"
#include "Logistics_internal.h"
#include "Errand_internal.h"   // Errand::Active / PlayerInTown, kMaxShopStops
#include "iaus/TownNeed.h"

#include <array>
#include <format>
#include <string>
#include <unordered_map>
#include <vector>

#include <spdlog/spdlog.h>

namespace MFO::Logistics::Town {

    static_assert(Iaus::kTownKinds == 5, "NeedCatOf maps every TownKind");

    namespace {
        // TownTuning::maxStops is refused above 5 (TownKnobRows): the trip and its ERND tail are sized for kMaxShopStops.
        static_assert(Errand::kMaxShopStops == 5, "TownKnobRows' maxStops range (1..5) must equal kMaxShopStops");

        TradeBridge::NeedCat::Kind NeedCatOf(Iaus::TownKind a_k) {
            switch (a_k) {
            case Iaus::TownKind::Health:  return TradeBridge::NeedCat::kPotHealth;
            case Iaus::TownKind::Stamina: return TradeBridge::NeedCat::kPotStamina;
            case Iaus::TownKind::Magicka: return TradeBridge::NeedCat::kPotMagicka;
            case Iaus::TownKind::Arrows:  return TradeBridge::NeedCat::kArrows;
            case Iaus::TownKind::Bolts:   return TradeBridge::NeedCat::kBolts;
            }
            return TradeBridge::NeedCat::kPotHealth;
        }

        struct Ledger {
            bool                                  init = false;      // last[] holds a baseline
            bool                                  tripThisWindow = false;
            std::array<int, Iaus::kTownKinds>     last{};
            Iaus::TownUsage                       use;
            Clock::time_point                     next{};
        };
        std::unordered_map<RE::FormID, Ledger> g_ledger;   // worker only

        std::array<int, Iaus::kTownKinds> StockOf(const Iaus::LootInv& a_inv) {
            std::array<int, Iaus::kTownKinds> s{};
            for (std::size_t i = 0; i < Iaus::kTownKinds; ++i) s[i] = Iaus::TownStock(static_cast<Iaus::TownKind>(i), a_inv);
            return s;
        }

        Iaus::TownUsage UsageOf(RE::FormID a_fid) {
            const auto it = g_ledger.find(a_fid);
            return it == g_ledger.end() ? Iaus::TownUsage{} : it->second.use;
        }

        std::string WantsLine(const std::vector<Iaus::TownWant>& a_w, bool a_history) {
            std::string s;
            for (const auto& w : a_w)
                s += std::format("{}{} {}/{} (floor {}, used {}, accrued {}, need {:.2f})", s.empty() ? "" : ", ", Iaus::TownKindName(w.kind), w.have,
                                 w.target, w.floor, w.used, w.accrued, w.need);
            return (s.empty() ? std::string("none") : s) + (a_history ? "" : " [no usage history: floors]");
        }

        std::vector<TradeBridge::NeedCat> ToNeeds(const std::vector<Iaus::TownWant>& a_w) {
            std::vector<TradeBridge::NeedCat> out;
            for (const auto& w : a_w)
                if (w.target > w.have) out.push_back({ static_cast<std::int32_t>(NeedCatOf(w.kind)), static_cast<std::int32_t>(w.target - w.have) });
            return out;
        }
    }

    bool IausGlobal() { return Config::g_iausTown.load() && Config::g_iausAvailable.load(); }

    bool IausOn(const FollowerState& a_state) { return IausGlobal() && a_state.mfoEnabled; }

    std::vector<TradeBridge::NeedCat> Needs(RE::Actor* a_follower, const FollowerState& a_state, bool a_log) {
        if (!a_follower) return {};
        const auto  fid   = a_follower->GetFormID();
        const auto& inv   = CachedLootInvOf(a_follower, a_state);
        const auto  use   = UsageOf(fid);
        const auto  wants = Iaus::TownWants(inv, Iaus::DefaultLootTuning(), use, Iaus::DefaultTownTuning());
        if (a_log) spdlog::info("[town] {:08X} wants: {}", fid, WantsLine(wants, use.history));
        return ToNeeds(wants);
    }

    int AmmoTarget(RE::Actor* a_follower, const FollowerState& a_state, bool a_bolt) {
        if (!a_follower) return 0;
        const auto& inv = CachedLootInvOf(a_follower, a_state);
        const auto  k   = a_bolt ? Iaus::TownKind::Bolts : Iaus::TownKind::Arrows;
        const auto  i   = static_cast<std::size_t>(k);
        const auto  use = UsageOf(a_follower->GetFormID());
        return Iaus::TownTarget(Iaus::TownFloor(k, inv, Iaus::DefaultLootTuning()), use.used[i], use.accrued[i], Iaus::DefaultTownTuning());
    }

    void NoteStock(RE::Actor* a_follower, const FollowerState& a_state, Clock::time_point a_now) {
        if (!a_follower || !Config::g_townErrands.load() || !IausOn(a_state)) return;
        const auto fid = a_follower->GetFormID();
        auto&      l   = g_ledger[fid];
        if (a_now < l.next) return;
        const float every = Iaus::DefaultTownTuning().usageSampleSec;
        l.next = a_now + std::chrono::milliseconds(static_cast<std::int64_t>(every * 1000.0f));
        if (Errand::Active(fid)) {   // his trip's buys and sales are not usage / accrual: drop the baseline, re-take it when he is back
            l.init = false;
            l.tripThisWindow = true;
            return;
        }
        const auto now = StockOf(CachedLootInvOf(a_follower, a_state));
        if (l.tripThisWindow && !Errand::PlayerInTown()) {   // the restock visit is over: a new window starts at what he carries now
            spdlog::info("[town] {:08X} restock window closed (used {}/{}/{}/{}/{}, accrued {}/{}/{}/{}/{} health/stamina/magicka/arrows/bolts): a new one starts",
                         fid, l.use.used[0], l.use.used[1], l.use.used[2], l.use.used[3], l.use.used[4],
                         l.use.accrued[0], l.use.accrued[1], l.use.accrued[2], l.use.accrued[3], l.use.accrued[4]);
            l.use = Iaus::TownUsage{};
            l.tripThisWindow = false;
            l.last = now;
            l.init = true;
            return;
        }
        if (!l.init) { l.last = now; l.init = true; return; }
        for (std::size_t i = 0; i < Iaus::kTownKinds; ++i) {
            const int d = now[i] - l.last[i];
            if (d < 0) l.use.used[i] += -d;
            else if (d > 0) l.use.accrued[i] += d;
            if (d != 0) l.use.history = true;
        }
        l.last = now;
    }

    void ClearTransientState() { g_ledger.clear(); }

#ifdef MFO_DEV_SELFTEST
    void DevNeeds(RE::Actor* a_follower, const FollowerState& a_state, bool a_healthAsZero, DevNeedsOut& a_out) {
        a_out = DevNeedsOut{};
        if (!a_follower) return;
        FollowerState off = a_state;
        off.iausCombat = false;   // Sentient AI OFF on the copy: town must not read it
        a_out.iausOn = IausOn(off);
        IausLootInvDirty();   // a fresh read (the self-test runs outside ServiceFollower: the cache's tick key is another follower's)
        Iaus::LootInv inv = CachedLootInvOf(a_follower, off);
        IausLootInvDirty();   // and none of this read survives into his next tick
        if (a_healthAsZero) inv.restore[Iaus::kRestoreHealth] = 0;
        const auto use   = UsageOf(a_follower->GetFormID());
        const auto wants = Iaus::TownWants(inv, Iaus::DefaultLootTuning(), use, Iaus::DefaultTownTuning());
        a_out.healthFloor = Iaus::TownFloor(Iaus::TownKind::Health, inv, Iaus::DefaultLootTuning());
        for (const auto& w : wants)
            if (w.kind == Iaus::TownKind::Health) { a_out.healthTarget = w.target; a_out.healthHave = w.have; }
        for (const auto& n : ToNeeds(wants))
            if (n.kind == TradeBridge::NeedCat::kPotHealth) a_out.healthQuota = n.quota;
        a_out.line = WantsLine(wants, use.history);
    }
#endif
}
