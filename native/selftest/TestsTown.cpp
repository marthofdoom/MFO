// THE TOWN SELF-TESTS (dev builds only; town redo T1, ClickUp 1dfcuabd3m2; plan Docs/research/2026-12/town-redo-plan.md 5.2). Town tests judge the
// DECISION through a dev seam and never walk (exclusive mode returns from ServiceFollower before errands, and no test may need a town, a vendor or a
// named follower). All read only form data, his inventory and the tuning table on the worker, and change nothing (DevPlanTown puts the switch and
// the table back before it returns).
//
//   town.needs_from_stock: the REAL town needs reader (logistics/TownPlan.cpp, Town::DevNeeds) on his real inventory with his health stock read as 0,
//     run twice on copies of his state, Sentient AI OFF and ON (his rows and his inventory untouched). PASS: IAUS town is on for both copies, the two
//     wants are identical (town reads no Sentient AI), and the wants name health with the plan's target: the loot side's healthTarget exactly with no
//     usage history (cold start), else the usage rule (ceil(usageGain x used - accrualCredit x accrued), at least the floor, at most
//     ceil(usageCapMult x floor)) over his ledger's window, and a buy quota of the whole target. BLOCKED when MFO.ini has bIausTown=0 or
//     bIausAvailable=0 (a user switch, not the code under test).
//   town.plan_switch_parity (acceptance a): the REAL Trip::Plan (Town::DevPlanTown) over three synthetic shops, with the same needs (his real wants,
//     health read as 0, Sentient AI OFF), once with IAUS town forced OFF (the compiled constants and the INI thresholds) and once forced ON with the
//     SHIPPED town table. PASS: the two plan lines and stop lists are identical AND are the expected trip (the stocked shop for the needs, the 150 g
//     seller; not the 60 g seller). It also proves town plans with Sentient AI off (the needs reach the stocked stop).
//   town.plan_reads_table (acceptance c, with town.table_hot_values): the same fixture planned ON with town.txt rows changed in the run's table
//     (sellGoldRef 200: the 150 g seller drops out; sellGoldRef 50: the 60 g seller joins). PASS: each plan is the one the edited row asks for. Together
//     with town.table_hot_values (the file reaches the live table) this is "editing town.txt changes the next plan, no restart".
//   town.table_hot_values: every TownTuning row reads back the value Data/SKSE/Plugins/MFO_Tuning/town.txt gives it (the shipped value for a row the
//     file leaves out): proves the file loaded on this install. BLOCKED when the file is not installed.

#include "selftest/SelfTest_internal.h"
#include "logistics/Logistics.h"
#include "iaus/LootNeed.h"
#include "iaus/TownNeed.h"
#include "logistics/InvSnapshot.h"
#include "Config.h"
#include "TradeBridge.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace MFO::SelfTest {

    namespace {

        bool TownSwitchesOn() { return Config::g_iausTown.load() && Config::g_iausAvailable.load(); }

        // The plan's target rule, written out here (not TownTarget) so the test is a second statement of it.
        int ExpectedTarget(int a_floor, bool a_history, int a_used, int a_accrued, const Iaus::TownTuning& a_t) {
            if (a_floor <= 0) return 0;
            if (!a_history) return a_floor;   // cold start: the table's target, the floor alone
            const float raw = std::ceil(a_t.usageGain * static_cast<float>(a_used) - a_t.accrualCredit * static_cast<float>(a_accrued));
            const float top = std::max(static_cast<float>(a_floor), std::ceil(a_t.usageCapMult * static_cast<float>(a_floor)));
            if (std::isnan(raw)) return a_floor;
            return static_cast<int>(std::min(std::max(raw, static_cast<float>(a_floor)), std::min(top, 2147483520.0f)));
        }

        Step NeedsStep(Ctx& c) {
            if (!TownSwitchesOn()) return Step::Blocked("bIausTown or bIausAvailable is 0 in MFO.ini: IAUS town is switched off on this install");
            if (!c.follower || !c.state) return Step::Retry("no follower / state");
            if (!InvSnap::Ready(c.follower)) return Step::Continue();   // INVARIANTS #84: his pack snapshot is not read yet
            Logistics::Town::DevNeedsOut o, on;
            Logistics::Town::DevNeeds(c.follower, *c.state, true, false, o);   // Sentient AI OFF
            Logistics::Town::DevNeeds(c.follower, *c.state, true, true, on);   // Sentient AI ON: must not change a thing
            const int floor = Iaus::DefaultLootTuning().healthTarget;
            const int want  = ExpectedTarget(floor, o.history, o.healthUsed, o.healthAccrued, Iaus::DefaultTownTuning());
            const std::string ev = std::format("iausOn(Sentient AI off)={} (on)={} health have {} target {} expected {} floor {} (loot healthTarget {}) quota {} "
                                               "history {} used {} accrued {} | off: {} | on: {}",
                                               o.iausOn, on.iausOn, o.healthHave, o.healthTarget, want, o.healthFloor, floor, o.healthQuota,
                                               o.history, o.healthUsed, o.healthAccrued, o.line, on.line);
            if (!o.iausOn || !on.iausOn) return Step::Fail("IAUS town is OFF for a copy of his state (it must not read iausCombat): " + ev);
            if (o.line != on.line || o.healthTarget != on.healthTarget) return Step::Fail("Sentient AI changes the town wants (town must not read it): " + ev);
            if (o.healthFloor != floor) return Step::Fail("the health floor is not the loot side's healthTarget: " + ev);
            if (o.healthHave != 0) return Step::Fail("his health stock was not read as 0: " + ev);
            if (o.healthTarget != want) return Step::Fail(std::string(o.history ? "the target is not the usage rule's" : "cold start: the target is not the table's healthTarget") + ": " + ev);
            if (o.healthQuota != o.healthTarget) return Step::Fail("the buy quota is not the whole target: " + ev);
            return Step::Pass(ev);
        }
        Step NeedsTimeout(Ctx&) { return Step::Retry("his inventory snapshot was never ready: the seam did not run"); }

        // ── the trip-plan fixture: three synthetic shops, Skyrim.esm sell forms (no list data) ──
        constexpr RE::FormID kIronDagger = 0x0001397E, kIronSword = 0x00012EB7;   // WEAP IronDagger / IronSword (as TestsStorage.cpp)
        constexpr std::uint32_t kSupplyKinds = 0x1Fu;   // NeedCat kPotHealth..kBolts: shop A stocks every town need, so none is unserved
        static_assert(TradeBridge::NeedCat::kPotHealth == 0 && TradeBridge::NeedCat::kBolts == 4, "kSupplyKinds covers kPotHealth..kBolts");

        std::vector<Logistics::Town::DevShop> Shops() {
            std::vector<Logistics::Town::DevShop> v(3);
            v[0].key = 0xDE500001; v[0].name = "dev shop A (stock)"; v[0].dist = 500.0f;  v[0].stock = kSupplyKinds;
            v[1].key = 0xDE500002; v[1].name = "dev shop B (150g)";  v[1].dist = 1500.0f; v[1].sell = { { kIronDagger, 150 } };
            v[2].key = 0xDE500003; v[2].name = "dev shop C (60g)";   v[2].dist = 2500.0f; v[2].sell = { { kIronSword, 60 } };
            return v;
        }
        Logistics::Town::DevPlanIn PlanIn(int a_force) {
            Logistics::Town::DevPlanIn in;
            in.healthAsZero = true;
            in.sentientAi = false;
            in.iausTown = a_force;
            in.shippedTable = true;
            in.minSell = Config::kErrandMinSellGoldDefault;   // the INI defaults: the fixture's sell values are set against them
            in.minPurse = Config::kErrandMinPurseDefault;
            return in;
        }
        std::string Stops(const Logistics::Town::DevPlanOut& a_o) {
            std::string s;
            for (const auto& st : a_o.stops) s += std::format("{}[{} needs {:#x} rows {} {}g]", s.empty() ? "" : " -> ", st.name, st.needKinds, st.sellRows, st.sellValue);
            return s.empty() ? std::string("no trip") : s;
        }
        // "" = the plan visits exactly a_names in that order, the stocked shop A carries every need, and a seller carries its one row.
        std::string Shape(const Logistics::Town::DevPlanOut& a_o, const std::vector<std::string>& a_names) {
            if (!a_o.ran) return "the planner did not run";
            if (a_o.stops.size() != a_names.size()) return std::format("{} stop(s), want {}", a_o.stops.size(), a_names.size());
            for (std::size_t i = 0; i < a_names.size(); ++i) {
                const auto& st = a_o.stops[i];
                if (st.name != a_names[i]) return std::format("stop {} is '{}', want '{}'", i + 1, st.name, a_names[i]);
                const bool isA = st.name == Shops()[0].name;
                if (isA && (st.needKinds != a_o.needKinds || !(st.needKinds & 1u) || st.sellRows != 0)) return std::format("shop A carries needs {:#x}, want every need {:#x} incl. health", st.needKinds, a_o.needKinds);
                if (!isA && (st.needKinds != 0 || st.sellRows != 1)) return std::format("'{}' carries needs {:#x} rows {}, want a sale of its one row", st.name, st.needKinds, st.sellRows);
            }
            return {};
        }
        const std::vector<std::string> kTwoStops   = { "dev shop A (stock)", "dev shop B (150g)" };
        const std::vector<std::string> kOneStop    = { "dev shop A (stock)" };
        const std::vector<std::string> kThreeStops = { "dev shop A (stock)", "dev shop B (150g)", "dev shop C (60g)" };

        Step ParityStep(Ctx& c) {
            if (!c.follower || !c.state) return Step::Retry("no follower / state");
            if (!InvSnap::Ready(c.follower)) return Step::Continue();
            const auto shops = Shops();
            Logistics::Town::DevPlanOut off, on;
            Logistics::Town::DevPlanTown(c.follower, *c.state, shops, PlanIn(0), off);
            Logistics::Town::DevPlanTown(c.follower, *c.state, shops, PlanIn(1), on);
            if (!off.error.empty() || !on.error.empty()) return Step::Fail("the fixture was refused: " + off.error + " | " + on.error);
            const std::string ev = std::format("needs {:#x} ({}) | OFF: {} | ON (shipped table): {} | OFF line: {} | ON line: {}", off.needKinds, off.wants,
                                               Stops(off), Stops(on), off.line, on.line);
            if (const auto bad = Shape(off, kTwoStops); !bad.empty()) return Step::Fail("bIausTown=0 plan is not the expected trip (" + bad + "): " + ev);
            if (off.line != on.line || Stops(off) != Stops(on)) return Step::Fail("IAUS town ON with the shipped table plans differently from OFF: " + ev);
            return Step::Pass(ev);
        }

        Step TableStep(Ctx& c) {
            if (!c.follower || !c.state) return Step::Retry("no follower / state");
            if (!InvSnap::Ready(c.follower)) return Step::Continue();
            const auto shops = Shops();
            Logistics::Town::DevPlanOut base, high, low;
            auto in = PlanIn(1);
            Logistics::Town::DevPlanTown(c.follower, *c.state, shops, in, base);
            in.knobs = { { "sellGoldRef", 200.0f } };
            Logistics::Town::DevPlanTown(c.follower, *c.state, shops, in, high);
            in.knobs = { { "sellGoldRef", 50.0f } };
            Logistics::Town::DevPlanTown(c.follower, *c.state, shops, in, low);
            if (!base.error.empty() || !high.error.empty() || !low.error.empty())
                return Step::Fail("the fixture was refused: " + base.error + " | " + high.error + " | " + low.error);
            const std::string ev = std::format("shipped: {} | town.sellGoldRef=200: {} | town.sellGoldRef=50: {}", Stops(base), Stops(high), Stops(low));
            if (const auto bad = Shape(base, kTwoStops); !bad.empty()) return Step::Fail("shipped table: " + bad + ": " + ev);
            if (const auto bad = Shape(high, kOneStop); !bad.empty()) return Step::Fail("sellGoldRef 200 did not drop the 150 g seller (" + bad + "): " + ev);
            if (const auto bad = Shape(low, kThreeStops); !bad.empty()) return Step::Fail("sellGoldRef 50 did not add the 60 g seller (" + bad + "): " + ev);
            return Step::Pass(ev);
        }
        Step PlanTimeout(Ctx&) { return Step::Retry("his inventory snapshot was never ready: the seam did not run"); }

        // The table town.txt asks for: the shipped table with each valid `town.<name>=<v>` line of the file applied (TuningFile.cpp RebuildTown's rule).
        // False when the file is not there or cannot be read.
        bool ExpectedFromFile(Iaus::TownTuning& a_out, int& a_lines) {
            namespace fs = std::filesystem;
            const fs::path p = fs::path("Data/SKSE/Plugins/MFO_Tuning") / "town.txt";
            std::error_code ec;
            if (!fs::is_regular_file(p, ec) || ec) return false;
            std::ifstream f(p, std::ios::binary);
            if (!f) return false;
            a_out = Iaus::ShippedTownTuning();
            a_lines = 0;
            std::string raw;
            while (std::getline(f, raw)) {
                if (const auto h = raw.find('#'); h != std::string::npos) raw.erase(h);
                const auto eq = raw.find('=');
                if (eq == std::string::npos) continue;
                auto trim = [](std::string s) {
                    const auto b = s.find_first_not_of(" \t\r\n\xEF\xBB\xBF");
                    const auto e = s.find_last_not_of(" \t\r\n");
                    return b == std::string::npos ? std::string{} : s.substr(b, e - b + 1);
                };
                const std::string name = trim(raw.substr(0, eq)), val = trim(raw.substr(eq + 1));
                if (name.rfind("town.", 0) != 0) continue;
                float v = 0.0f;
                const auto r = std::from_chars(val.data(), val.data() + val.size(), v);
                if (!val.empty() && r.ec == std::errc() && r.ptr == val.data() + val.size() && Iaus::SetTownKnob(a_out, name.substr(5), v)) ++a_lines;
            }
            return true;
        }

        // "" = every row matches; else the first mismatches.
        std::string TableDiff(const Iaus::TownTuning& a_want) {
            std::string diff;
            for (const auto& r : Iaus::TownKnobRows()) {
                float live = 0.0f, want = 0.0f;
                Iaus::GetTownKnob(Iaus::DefaultTownTuning(), r.name, live);
                Iaus::GetTownKnob(a_want, r.name, want);
                if (live != want) diff += std::format("{}{} live {} file {}", diff.empty() ? "" : ", ", r.name, live, want);
            }
            return diff;
        }

        Step HotStep(Ctx& c) {
            Iaus::TownTuning want;
            int lines = 0;
            if (!ExpectedFromFile(want, lines)) return Step::Blocked("Data/SKSE/Plugins/MFO_Tuning/town.txt is not installed (or cannot be read)");
            const std::string diff = TableDiff(want);
            if (!diff.empty()) return c.elapsed < 10.0f ? Step::Continue()   // a file saved a moment ago settles in ~2-4 s (TuningFile's stable-stamp rule)
                                                        : Step::Fail("the live TownTuning does not hold town.txt's values after 10 s: " + diff);
            return Step::Pass(std::format("all {} TownTuning rows read back town.txt ({} valid town.* line(s) in the file)", Iaus::TownKnobRows().size(), lines));
        }
        Step HotTimeout(Ctx&) {
            Iaus::TownTuning want;
            int lines = 0;
            if (!ExpectedFromFile(want, lines)) return Step::Blocked("town.txt not installed");
            const std::string diff = TableDiff(want);
            return diff.empty() ? Step::Pass("all TownTuning rows read back town.txt (at the timeout)") : Step::Fail("live TownTuning != town.txt: " + diff);
        }
    }

    void RegisterTown() {
        Register(Peaceful({ "town.needs_from_stock", "1dfcuabd3m2 T1",
                   "out of combat; no fixture: the real town needs reader on his inventory through the dev seam, his health stock read as 0, Sentient AI off and on (copies)",
                   60.0f, nullptr, nullptr, NeedsStep, NeedsTimeout }));
        Register(Peaceful({ "town.plan_switch_parity", "1dfcuabd3m2 T1 (acceptance a)",
                   "out of combat; no fixture: the real Trip::Plan over three synthetic shops through the dev seam, IAUS town forced off then on (shipped table)",
                   60.0f, nullptr, nullptr, ParityStep, PlanTimeout }));
        Register(Peaceful({ "town.plan_reads_table", "1dfcuabd3m2 T1 (acceptance c)",
                   "out of combat; no fixture: the real Trip::Plan over three synthetic shops through the dev seam, town.sellGoldRef changed in the run's table",
                   60.0f, nullptr, nullptr, TableStep, PlanTimeout }));
        Register(Peaceful({ "town.table_hot_values", "1dfcuabd3m2 T1",
                   "out of combat; no fixture: reads MFO_Tuning/town.txt and the live TownTuning (worker)",
                   60.0f, nullptr, nullptr, HotStep, HotTimeout }));
    }
}
