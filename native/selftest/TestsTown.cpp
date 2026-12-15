// THE TOWN SELF-TESTS (dev builds only; town redo T1, ClickUp 1dfcuabd3m2; plan Docs/research/2026-12/town-redo-plan.md 5.2). Town tests judge the
// DECISION through a dev seam and never walk (exclusive mode returns from ServiceFollower before errands, and no test may need a town, a vendor or a
// named follower). Both read only form data, his inventory and the tuning table on the worker, and change nothing.
//
//   town.needs_from_stock: the REAL town needs reader (logistics/TownPlan.cpp, Town::DevNeeds) on his real inventory with his health stock read as 0
//     and Sentient AI forced OFF on a copy of his state (his rows and his inventory untouched). PASS: IAUS town is on for the Sentient-AI-off copy, and
//     the wants name health with a target at least the loot side's healthTarget (the floor; above it only by his usage since the last restock) and a
//     buy quota of the whole target. BLOCKED when MFO.ini has bIausTown=0 or bIausAvailable=0 (a user switch, not the code under test).
//   town.table_hot_values: every TownTuning row reads back the value Data/SKSE/Plugins/MFO_Tuning/town.txt gives it (the shipped value for a row the
//     file leaves out): proves the file loaded on this install. BLOCKED when the file is not installed.

#include "selftest/SelfTest_internal.h"
#include "logistics/Logistics.h"
#include "iaus/LootNeed.h"
#include "iaus/TownNeed.h"
#include "logistics/InvSnapshot.h"
#include "Config.h"

#include <charconv>
#include <filesystem>
#include <format>
#include <fstream>
#include <sstream>
#include <string>

namespace MFO::SelfTest {

    namespace {

        bool TownSwitchesOn() { return Config::g_iausTown.load() && Config::g_iausAvailable.load(); }

        Step NeedsStep(Ctx& c) {
            if (!TownSwitchesOn()) return Step::Blocked("bIausTown or bIausAvailable is 0 in MFO.ini: IAUS town is switched off on this install");
            if (!c.follower || !c.state) return Step::Retry("no follower / state");
            if (!InvSnap::Ready(c.follower)) return Step::Continue();   // INVARIANTS #84: his pack snapshot is not read yet
            Logistics::Town::DevNeedsOut o;
            Logistics::Town::DevNeeds(c.follower, *c.state, true, o);
            const int floor = Iaus::DefaultLootTuning().healthTarget;
            const std::string ev = std::format("iausOn(Sentient AI off)={} health have {} target {} floor {} (loot healthTarget {}) quota {} | {}",
                                               o.iausOn, o.healthHave, o.healthTarget, o.healthFloor, floor, o.healthQuota, o.line);
            if (!o.iausOn) return Step::Fail("IAUS town is OFF for the Sentient-AI-off copy of his state (it must not read iausCombat): " + ev);
            if (o.healthFloor != floor) return Step::Fail("the health floor is not the loot side's healthTarget: " + ev);
            if (o.healthHave != 0 || o.healthTarget < floor || o.healthQuota != o.healthTarget) return Step::Fail("no health want of the restock target: " + ev);
            return Step::Pass(ev);
        }
        Step NeedsTimeout(Ctx&) { return Step::Retry("his inventory snapshot was never ready: the seam did not run"); }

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
                   "out of combat; no fixture: the real town needs reader on his inventory through the dev seam, his health stock read as 0, Sentient AI off on a copy",
                   60.0f, nullptr, nullptr, NeedsStep, NeedsTimeout }));
        Register(Peaceful({ "town.table_hot_values", "1dfcuabd3m2 T1",
                   "out of combat; no fixture: reads MFO_Tuning/town.txt and the live TownTuning (worker)",
                   60.0f, nullptr, nullptr, HotStep, HotTimeout }));
    }
}
