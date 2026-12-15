// logistics/TownPlan.cpp -- IAUS TOWN, the engine side (town redo T1, ClickUp 1dfcuabd3m2; plan Docs/research/2026-12/town-redo-plan.md 1.4 + 5.1).
//
// Town is IAUS for every managed follower, whatever his Sentient AI box says (marth 11-30): Town::IausOn reads bIausTown, bIausAvailable and
// mfoEnabled, never iausCombat. Under it the town BUY NEEDS come from his stock (the loot side's cached LootInv, the ONE stock reader) and his
// RESTOCK TARGET (iaus/TownNeed.h TownWants), not from the supply gambit rows (plan Q1 option A, refined by marth 2026-12-15: "IAUS targets based
// on usage/accrual since last restock"). The supply rows still drive LOOTING. bIausTown=0 leaves today's gambit-row loop (Economy.cpp) untouched.
//
// THE USAGE LEDGER (session only, NOT saved: no co-save change; a load starts every follower cold, the floor alone): every usageSampleSec of his
// service tick, his stock of each TownKind is compared with the last sample. A drop is USED (drunk, shot, handed to the player), a rise is ACCRUED
// (looted, given by the player). A RESTOCK is a town errand trip (Errand.cpp StartTrip calls NoteRestock; Errand::Active while it lasts, the
// off-screen sim included) OR a trade order for him (Economy.cpp calls NoteRestock at a proximity trade's dispatch, bProximityTrading=1; then
// TradeBridge::HasLiveOrder while it is in flight). A restock in
// progress is checked on EVERY call, never only at a sample: while it lasts nothing is sampled and the baseline is dropped, and the baseline is
// re-taken one sample period after it was last seen (the trade's goods have landed), so neither a trip's nor a proximity trade's buys and sales are
// ever usage or accrual. The window (what the target reads) restarts at the first settled sample after a restock once the player's town is no
// longer the town of the restock (he left, or fast-travelled town to town), or at once when the restock was outside any town: "since the last
// restock", and the target stays steady for the live re-checks of that visit (PlanLiveNeeds, the missed-buy watch). The ledger runs whatever
// bTownErrands says (a proximity trade is a restock too); with errands AND proximity trading off nothing restocks, so nothing buys to the target.
// One "[town] ... restock window closed" line per close (at most one a minute per follower, the quiet ones counted).

// THREADING: everything here runs on the pump's AddTask worker inside ServiceFollower (g_svc set), like the loot plan whose cache it reads. The
// ledger is worker-only, no lock; ClearTransientState runs from Upkeep.cpp's logistics reset with the worker drained (as the loot maps beside it).
#include "PCH.h"
#include "Logistics_internal.h"
#include "Errand_internal.h"   // Errand::Active / PlayerInTown, kMaxShopStops
#include "iaus/TownNeed.h"
#include "TradeBridge.h"        // HasLiveOrder: a proximity trade in flight is a restock
#include "Config.h"

#include <array>
#include <cmath>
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
            bool                                  init = false;       // last[] holds a baseline
            bool                                  restocked = false;  // a restock (trip or trade) happened this window
            RE::FormID                            restockTown = 0;    // the player's town when the restock was last seen (0 = none)
            std::array<int, Iaus::kTownKinds>     last{};
            Iaus::TownUsage                       use;
            Clock::time_point                     next{};
            Clock::time_point                     nextCloseLog{};
            int                                   quietCloses = 0;    // closes not logged (the 60 s rate limit)
        };
        std::unordered_map<RE::FormID, Ledger> g_ledger;   // worker only

#ifdef MFO_DEV_SELFTEST
        int g_devForceIaus = -1;   // DevPlanTown only, for ONE synchronous Trip::Plan call on the worker: -1 = the switches, 0 = off, 1 = on
#endif

        Clock::duration SamplePeriod() {
            return std::chrono::milliseconds(static_cast<std::int64_t>(Iaus::DefaultTownTuning().usageSampleSec * 1000.0f));   // 1..3600 s (TownKnobRows)
        }

        // A restock is in progress (or has just started): no sample, the baseline is dropped and re-taken one sample period after the last sight.
        void MarkRestock(Ledger& a_l, Clock::time_point a_now) {
            a_l.init = false;
            a_l.restocked = true;
            a_l.restockTown = Errand::detail::PlayerTownId();
            a_l.next = a_now + SamplePeriod();
        }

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

    bool IausGlobal() {
#ifdef MFO_DEV_SELFTEST
        if (g_devForceIaus >= 0) return g_devForceIaus == 1;
#endif
        return Config::g_iausTown.load() && Config::g_iausAvailable.load();
    }

    bool IausOn(const FollowerState& a_state) { return IausGlobal() && a_state.mfoEnabled; }

    int MinSellGold(int a_ini) {
        if (!IausGlobal()) return a_ini;
        return static_cast<int>(std::lround(Iaus::TownSeeded(Iaus::DefaultTownTuning().sellGoldRef, Iaus::ShippedTownTuning().sellGoldRef, a_ini,
                                                             Config::kErrandMinSellGoldDefault)));
    }

    int MinPurse(int a_ini) {
        if (!IausGlobal()) return a_ini;
        return static_cast<int>(std::lround(Iaus::TownSeeded(Iaus::DefaultTownTuning().wishPurseRef, Iaus::ShippedTownTuning().wishPurseRef, a_ini,
                                                             Config::kErrandMinPurseDefault)));
    }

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

    void NoteRestock(RE::FormID a_follower) {
        if (!a_follower || !IausGlobal()) return;
        MarkRestock(g_ledger[a_follower], Clock::now());
    }

    void NoteStock(RE::Actor* a_follower, const FollowerState& a_state, Clock::time_point a_now) {
        if (!a_follower || !IausOn(a_state)) return;
        const auto fid = a_follower->GetFormID();
        auto&      l   = g_ledger[fid];
        // EVERY call, before the cadence (review F1): his trip (on screen or simulated) or a trade order in flight is a restock.
        if (Errand::Active(fid) || TradeBridge::HasLiveOrder(fid)) { MarkRestock(l, a_now); return; }
        if (a_now < l.next) return;
        l.next = a_now + SamplePeriod();
        const auto now = StockOf(CachedLootInvOf(a_follower, a_state));
        const RE::FormID town = Errand::detail::PlayerTownId();
        if (l.restocked && (l.restockTown == 0 || town != l.restockTown)) {   // the restock visit is over: a new window starts at what he carries now
            if (a_now >= l.nextCloseLog) {
                spdlog::info("[town] {:08X} restock window closed ({}; used {}/{}/{}/{}/{}, accrued {}/{}/{}/{}/{} health/stamina/magicka/arrows/bolts{}): "
                             "a new one starts",
                             fid, l.restockTown == 0 ? "the restock was outside a town" : town == 0 ? "the player left the town" : "the player is in another town",
                             l.use.used[0], l.use.used[1], l.use.used[2], l.use.used[3], l.use.used[4],
                             l.use.accrued[0], l.use.accrued[1], l.use.accrued[2], l.use.accrued[3], l.use.accrued[4],
                             l.quietCloses ? std::format("; {} earlier close(s) not logged", l.quietCloses) : std::string{});
                l.nextCloseLog = a_now + std::chrono::seconds(60);
                l.quietCloses = 0;
            } else {
                ++l.quietCloses;
            }
            l.use = Iaus::TownUsage{};
            l.restocked = false;
            l.restockTown = 0;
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

    void Forget(RE::FormID a_follower) { g_ledger.erase(a_follower); }

    void ClearTransientState() { g_ledger.clear(); }

#ifdef MFO_DEV_SELFTEST
    namespace {
        // His inventory read fresh through the ONE stock reader with the given Sentient AI value on a copy of his state, health optionally read as 0.
        Iaus::LootInv DevInv(RE::Actor* a_follower, const FollowerState& a_state, bool a_sentientAi, bool a_healthAsZero, bool& a_iausOn) {
            FollowerState copy = a_state;
            copy.iausCombat = a_sentientAi;   // town must not read it
            a_iausOn = IausOn(copy);
            IausLootInvDirty();   // a fresh read (the self-test runs outside ServiceFollower: the cache's tick key is another follower's)
            Iaus::LootInv inv = CachedLootInvOf(a_follower, copy);
            IausLootInvDirty();   // and none of this read survives into his next tick
            if (a_healthAsZero) inv.restore[Iaus::kRestoreHealth] = 0;
            return inv;
        }

        // The run's switch and table for ONE synchronous call on the worker (TuningFile::Poll swaps the live table on this same thread, between laps,
        // so nothing else reads or writes it while this holds it); both are put back on every return.
        struct DevRun {
            Iaus::TownTuning saved;
            DevRun(int a_force, const Iaus::TownTuning& a_table) : saved(Iaus::LiveTownTuning()) {
                g_devForceIaus = a_force;
                Iaus::LiveTownTuning() = a_table;
            }
            ~DevRun() {
                Iaus::LiveTownTuning() = saved;
                g_devForceIaus = -1;
            }
            DevRun(const DevRun&) = delete;
            DevRun& operator=(const DevRun&) = delete;
        };
    }

    void DevNeeds(RE::Actor* a_follower, const FollowerState& a_state, bool a_healthAsZero, bool a_sentientAi, DevNeedsOut& a_out) {
        a_out = DevNeedsOut{};
        if (!a_follower) return;
        const Iaus::LootInv inv = DevInv(a_follower, a_state, a_sentientAi, a_healthAsZero, a_out.iausOn);
        const auto use   = UsageOf(a_follower->GetFormID());
        const auto wants = Iaus::TownWants(inv, Iaus::DefaultLootTuning(), use, Iaus::DefaultTownTuning());
        constexpr auto h = static_cast<std::size_t>(Iaus::TownKind::Health);
        a_out.history       = use.history;
        a_out.healthUsed    = use.used[h];
        a_out.healthAccrued = use.accrued[h];
        a_out.healthFloor   = Iaus::TownFloor(Iaus::TownKind::Health, inv, Iaus::DefaultLootTuning());
        for (const auto& w : wants)
            if (w.kind == Iaus::TownKind::Health) { a_out.healthTarget = w.target; a_out.healthHave = w.have; }
        for (const auto& n : ToNeeds(wants))
            if (n.kind == TradeBridge::NeedCat::kPotHealth) a_out.healthQuota = n.quota;
        a_out.line = WantsLine(wants, use.history);
    }

    void DevPlanTown(RE::Actor* a_follower, const FollowerState& a_state, const std::vector<DevShop>& a_shops, const DevPlanIn& a_in, DevPlanOut& a_out) {
        a_out = DevPlanOut{};
        if (!a_follower) { a_out.error = "no follower"; return; }
        const auto fid = a_follower->GetFormID();
        // The run's table: the shipped one or the live (town.txt) one, with the fixture's rows on top (SetTownKnob: the file's own edit surface).
        Iaus::TownTuning table = a_in.shippedTable ? Iaus::ShippedTownTuning() : Iaus::LiveTownTuning();
        for (const auto& [name, v] : a_in.knobs) {
            std::string why;
            if (!Iaus::SetTownKnob(table, name, v, &why)) { a_out.error = std::format("town.{}={} refused: {}", name, v, why); return; }
        }
        // Every sell form resolves (Skyrim.esm forms only, by the test's contract).
        for (const auto& sh : a_shops)
            for (const auto& [form, gold] : sh.sell)
                if (!RE::TESForm::LookupByID<RE::TESBoundObject>(form)) { a_out.error = std::format("sell form {:08X} does not resolve", form); return; }

        const DevRun run(a_in.iausTown < 0 ? -1 : (a_in.iausTown > 0 ? 1 : 0), table);
        // THE NEEDS: the real reader (TownWants through his cached LootInv) under the run's table. Both switch values get the SAME needs, so the
        // comparison isolates Trip::Plan (the OFF needs path, the supply gambit loop in Economy.cpp, is not changed by T1).
        bool iausOn = false;
        const Iaus::LootInv inv = DevInv(a_follower, a_state, a_in.sentientAi, a_in.healthAsZero, iausOn);
        const auto use   = UsageOf(fid);
        const auto wants = Iaus::TownWants(inv, Iaus::DefaultLootTuning(), use, Iaus::DefaultTownTuning());
        const auto needs = ToNeeds(wants);
        a_out.wants = WantsLine(wants, use.history);
        for (const auto& n : needs) a_out.needKinds |= 1u << n.kind;
        // A need no synthetic shop stocks would reach Reopen::NoteUnserved (his real carried-need memo): refused, the fixture must stock it.
        std::uint32_t stocked = 0;
        for (const auto& sh : a_shops) stocked |= sh.stock;
        if ((a_out.needKinds & ~stocked) != 0) {
            a_out.error = std::format("need kinds {:#x} are stocked by no synthetic shop (the fixture must stock every need: {})", a_out.needKinds & ~stocked, a_out.wants);
            return;
        }

        // THE SHOPS: synthetic candidates and their evaluations (what EconomyErrandPlan hands Trip::Plan for a real shop). No chest (0): no crowd,
        // no last-seen stock, the stock evidence is the fixture's bits; no vendor actor, no faction, no position (the straight-line distance).
        std::vector<Errand::Trip::Cand> cands;
        std::vector<ErrandPlanned>      planned;
        cands.reserve(a_shops.size());
        planned.reserve(a_shops.size());
        for (const auto& sh : a_shops) {
            Errand::Trip::Cand c;
            c.key = sh.key;
            c.name = sh.name;
            c.dist = sh.dist;
            c.needCarry = sh.stock;
            c.needStock = sh.stock;
            cands.push_back(std::move(c));
            ErrandPlanned p;
            p.vendorKey = sh.key;
            for (const auto& [form, gold] : sh.sell) {
                TradeBridge::SellRow r;
                r.obj = RE::TESForm::LookupByID<RE::TESBoundObject>(form);
                r.count = 1;
                r.value = gold;
                p.sell.push_back(r);
                p.sellValue += gold;
            }
            p.sellRows = static_cast<int>(p.sell.size());
            p.needs = needs;
            p.needKinds = a_out.needKinds;
            p.purse = a_in.purse;
            p.chestGold = sh.chestGold;
            planned.push_back(std::move(p));
        }
        Errand::Trip::Inputs tin;
        tin.follower = fid;
        tin.from = a_follower->GetPosition();
        tin.carry = a_in.carry;
        tin.minSell = a_in.minSell;
        tin.minPurse = a_in.minPurse;
        std::vector<Errand::Stop> stops;
        a_out.ran = true;
        a_out.planned = Errand::Trip::Plan(cands, planned, tin, stops, a_out.line);
        for (const auto& st : stops) {
            DevPlanOut::StopOut o;
            o.name = st.vendorName;
            if (st.order) { o.needKinds = st.order->needKinds; o.sellRows = st.order->sellRows; o.sellValue = st.order->sellValue; }
            a_out.stops.push_back(std::move(o));
        }
    }
#endif
}
