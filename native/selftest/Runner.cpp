// THE SELF-TEST RUNNER (dev builds only; Docs/SELFTEST.md).
//
// THE GAMBIT IS A STANDING MARKER, NOT AN ACTION. A follower runs self-tests while his COMBAT table holds
// an ENABLED rule whose action is act.dev_selftest (board label "DEV: run self-tests"; its WHEN cell is
// not read). The Evaluator SKIPS that rule (Evaluator.cpp), so it never wins a scan and never takes a
// tick from the follower's real gambits, which are exactly what most tests watch.
//
// PER FOLLOWER, ONE TEST AT A TIME, on the AddTask worker (Scheduler::Tick, worker-serial like the rest of
// the tick, #4):
//   pick   -- once a second, the first test that is not COMPLETE, not RETIRED for this load, not running on another
//             follower, not backing off for this follower, and whose precondition() returns nullptr. Order: FEWEST
//             ATTEMPTS THIS LOAD FIRST, registry order inside a tie, so a test that has never run always goes before a re-try;
//   fixtures -- the missing items / spells it asked for are added on the MAIN thread (Fixtures.cpp); the
//             run waits for that ack (10 s, else ABORT, loud);
//   drive  -- step() every 0.5 s of unpaused run time until it returns a verdict or the timeout fires
//             (onTimeout(), default RETRY "no verdict within the timeout": a timer alone is never a FAIL);
//   end    -- PASS / FAIL: logged as `[selftest] PASS|FAIL <id> <evidence>`, kept in g_results (the 'MFST'
//             co-save) and never run again; RETRY / ABORT: logged, stays pending, 30 s backoff on that
//             follower. Every end removes the run's fixtures (only what it added).
//   budget -- THE ATTEMPT BUDGET (marth 2026-12-14: "i dont want to run into this again, make sure opus fixes every current and future
//             test"). EVERY end that is not complete counts, whatever its kind (RETRY, RetryCant, ABORT, timeout, intruder hold): a test
//             gets kAttemptCap of them per load (all followers), a t=0 spawn-gate refusal counts toward its own budget (MeasureStats.h Refusals) instead, and
//             Step::Blocked retires at once. On exhaustion the test is RETIRED for this load with one WARN line naming the last reason
//             (not persisted: the next load tries it again). No test opts in: Finish() is the only end, so every test inherits it.
// A run whose follower leaves the party, dies, or loses the rule is aborted the same way.
//
// SELF-DRIVING (marth 2026-11-10: "It needs to be able to test everything on its own."): a test no longer waits for the follower's
// board to hold what it watches. Its fixtures() asks for TEMP ROWS, a CLASS SNAPSHOT, a SPAWNED HOSTILE, memory-only PROBE flags (Setup.cpp,
// Fixtures.cpp); the runner applies them when the fixtures are in, and Finish() puts every one back, on every way a run can end.
// The game being paused (menus) freezes run time; nothing is judged while paused.
//
// THREADING: g_runs / g_seen / g_pick / g_backoff are WORKER-ONLY (no lock: the worker is serial, the save
// callback pauses the pump, ResetAllState / LoadCallback run with it stopped). The shared state (results,
// ledger, acks) is under the LEAF lock g_mx, never held across an engine call.

#include "selftest/RunnerCalc.h"
#include "selftest/SelfTest_internal.h"
#include "selftest/Measure.h"
#include "selftest/MeasureStats.h"   // Refusals
#include "selftest/Repeat.h"
#include "logistics/InvSnapshot.h"   // INVARIANTS #84
#include "Followers.h"
#include "Vocabulary.h"
#include "Config.h"
#include "classes/Classes.h"
#include "MainThread.h"
#include "apmf/APMFBridge.h"   // DevClearCarriers (M-C0)
#include "cast/Actuation.h"   // IsSummonSpell (the reachability guard)

#include <algorithm>
#include <set>
#include <fstream>
#include <optional>
#include <string_view>
#include <unordered_set>

namespace MFO::SelfTest {

    namespace {
        using Clock = std::chrono::steady_clock;

        std::vector<TestDef>& Reg() {
            static std::vector<TestDef> r;
            return r;
        }

        struct Run {
            const TestDef* def = nullptr;
            std::uint32_t  token = 0;
            bool           fixturesReady = false;
            float          fixtureWait = 0.0f;
            float          elapsed = 0.0f;
            float          sinceStep = 1.0e9f;   // step on the first drive tick
            Clock::time_point startedAt{};
            Scratch        s;
            std::string    fixtureNote;
            FixtureRequest req;                 // kept: the spawn spec and the rows are applied/undone from it
            RunSetup       setup;
            bool           setupApplied = false;
            bool           spawnRun = false;
            int            respawnsLeft = 0;
            bool           everInCombat = false;
            float          graceUntil = 0.0f;   // run seconds: until then a spawn run counts as "in combat" (the hostile is walking up)
            float          outSince = -1.0f;    // run seconds he was first seen OUT of combat after the fight began, the foe alive (-1 = in combat)
            int            reengages = 0;       // fight restarts the runner issued this run (kReengageMax)
        };

        // WORKER-ONLY (see the header comment).
        bool                                                   g_registered = false;   // per launch
        std::unordered_map<RE::FormID, Run>                    g_runs;
        std::unordered_map<RE::FormID, float>                  g_seen;   // unpaused party seconds
        std::unordered_map<RE::FormID, float>                  g_pick;   // seconds until the next pick
        std::map<std::pair<RE::FormID, std::string>, Clock::time_point> g_backoff;
        std::uint32_t                                          g_nextToken = 1;
        Clock::time_point                                      g_last{};
        float                                                  g_orphanWait = 0.0f;
        float                                                  g_classWait = 0.0f;
        // The last precondition answer per test id ("" = it could start): a pending test whose input is missing (the class add-on, a second
        // ally, Harbinger) must not keep the final line from ever printing. WORKER-ONLY.
        std::map<std::string, std::string>                     g_lastPre;
        std::set<std::string>                                  g_gateRefused;   // WORKER: tests whose last start was refused by the spawn gate (bystander / location); cleared when one starts or completes
        struct IdleSaid { std::string key; bool asked = false; };   // the WAITING reasons last said for a follower
        std::map<RE::FormID, IdleSaid>                         g_idle;
        bool                                                   g_doneSaid = false;
        // THE ATTEMPT BUDGET (see the header): per TEST across every follower, one load, cleared by ClearAll. WORKER-ONLY.
        //   g_attempts  every non-complete end of a run that got past the spawn gate (RETRY of ANY kind, ABORT, timeout, intruder hold);
        //   g_refusals  t=0 spawn-gate refusals (WHERE the follower stands, not the test: a separate budget, MeasureStats.h Refusals);
        //   g_retired   tests retired for THIS LOAD ONLY (no persisted result), g_retiredWhy the line that retired each.
        // 1214b: costparity.concentration x11, summon.count_one_holds x9 starved 43 tests, because only RetryCant counted (the old kRetryCap)
        // and the pick took the first test in registry order, so a re-try always went before a test that had never run.
        std::map<std::string, int>                             g_attempts;
        std::map<std::string, Calc::Refusals>                  g_refusals;
        std::set<std::string>                                  g_retired;
        std::map<std::string, std::string>                     g_retiredWhy;

        constexpr float kPickEverySec   = 1.0f;
        // TestDef::quiet. A pending quiet test whose precondition passes on an idle follower while other runs exist holds back every NEW start
        // for this long (refreshed on each 1 s pick pass of that follower), so the running tests drain and the quiet one gets its window.
        // 5 s = five pick passes: one missed pass never drops the hold. WORKER-only.
        constexpr auto  kQuietHoldSec   = std::chrono::seconds(5);
        std::set<std::string, std::less<>> g_thisLoad;       // tests completed this load (the stored ones are counted apart)
        std::map<RE::FormID, int>          g_repeatRuns;     // repeated-test runs begun per follower this load
        std::map<RE::FormID, int>          g_yields;         // picks a follower has waited for another to take a repeat
        constexpr int                      kYieldMax = 5;
        Clock::time_point g_quietHoldUntil{};
        constexpr float kStepEverySec   = 0.5f;
        constexpr float kFixtureWaitSec = 10.0f;
        constexpr auto  kBackoff        = std::chrono::seconds(30);
        constexpr int   kAttemptCap     = 3;   // non-complete ends of one test (all followers, every kind) before it is retired for this load
        // Registration guard (Register): a timeout must be finite and inside (0, kMaxTimeoutSec]; the run's own bound is what makes every
        // attempt end, so a test without one is refused at registration (ERROR), never discovered in a field round.
        constexpr float kMaxTimeoutSec  = 900.0f;
        constexpr float kOrphanRetrySec = 30.0f;
        // Run seconds a spawn run counts as "in combat" while the hostile walks up. SOURCE: the Deck runs 1207c and 1207d saw the spawned foe's
        // combat controller start 5.5 s and 10 s after the spawn (costparity.concentration RETRYd at t=10.4 s under the old 10 s grace); 20 s is
        // twice the slowest observed start.
        constexpr float kSpawnGraceSec  = 20.0f;
        // THE FIGHT FIXTURE KEPT ALIVE (field 1214c: carrier.pairs RETRYd "the fight ended first" twice on Adelinda, t=20.5 s and t=42.9 s, each
        // 0.1-0.2 s after Harbinger's held-engagement anomaly "NO PATH PROGRESS for 20 s ... no attack or cast on it" DROPPED the engagement
        // with StopCombat (APMF.log 28408, 33844) while the lent-health foe stood alive). The fight is the FIXTURE, not what the test judges, so
        // the runner starts it again the way it started it (StartFoeCombat, both ways), logged each time, bounded, with a short fresh grace:
        //   kReengageAfterSec  he must be out of combat this long, the foe alive, before a restart (a one-tick IsInCombat flap is not an end);
        //   kReengageGraceSec  run seconds the restarted fight counts as "in combat" while it re-forms;
        //   kReengageMax       restarts per run; after that the test's own "the fight ended" verdict stands.
        constexpr float kReengageAfterSec = 1.0f;
        constexpr float kReengageGraceSec = 5.0f;
        constexpr int   kReengageMax      = 3;
        // A run that must stay OUT of combat never runs beside a spawn (fight) run: another follower's spawned foe puts the whole party in
        // combat and the test's out-of-combat situation is gone (field 1214c: all nine load-1 summon RETRYs were "combat started" at t <= 1.3 s,
        // inside Cicero's 420 s class.ally_buff_strength fight). DECLARED per test (TestDef::peace, review F4 of 69fd1931: storage.chest_roundtrip,
        // hms.* and the substrate quiet window too); a run with a summon spec or any temp LOGISTICS row (logistics rows stop in combat) counts
        // as peaceful even undeclared. TO ADD a peaceful test: Register(Peaceful({ ... })) -- nothing here changes.
        bool NeedsPeace(const TestDef& a_def, const FixtureRequest& a_req) {
            return a_def.peace || a_req.summon.on ||
                   std::any_of(a_req.rows.begin(), a_req.rows.end(), [](const TempRow& t) { return t.table == Table::Logistics; });
        }
        constexpr const char* kIniPath  = "Data/SKSE/Plugins/MFO_SelfTest.ini";

        const char* WordOf(Verdict v) {
            return v == Verdict::Pass ? "PASS" : v == Verdict::Fail ? "FAIL" : v == Verdict::Info ? "INFO" : "RETRY";
        }
        const char* NameOf(RE::Actor* a) {
            const char* n = a ? a->GetName() : nullptr;
            return (n && *n) ? n : "?";
        }

        bool HasRunnerRule(const FollowerState& a_st) {
            for (const auto& g : a_st.combat())
                if (g.enabled && g.actionOpcode == Vocab::kActDevSelftest) return true;
            return false;
        }

        // `[selftest] pending: ...` (marth 2026-11-09: "the test gambit should also log which tests are
        // still pending"). a_detail = one line per test (after a load), else the one summary line.
        // When nothing is pending: `[selftest] ALL DONE: PASS n, FAIL n, MANUAL n (ids), INFO n` (marth 2026-11-10).
        void LogPending(const char* a_why, bool a_detail) {
            std::vector<const TestDef*>   pending;
            std::map<std::string, Result> results;
            {
                std::lock_guard lk(g_mx);
                results = g_results;
            }
            std::erase_if(results, [](const auto& kv) { return kv.first.starts_with('_'); });   // bookkeeping markers (ApplyCodeRetestRowOrder) are not results
            // ORPHANS (field 1214c saved-FAIL triage): results stored by ANOTHER DLL (an unmerged branch's dev build: 11 anim.* + 12 g0b.* on the
            // Deck) are not tests of this DLL. They were counted and listed as "done" (live2 MFO.log:429 "complete 57" with 34 of this DLL's tests
            // done). Kept in the co-save (that DLL still reads its own), left out of every count here and named on one line.
            std::string orphans;
            std::size_t orphanCount = 0;
            std::erase_if(results, [&](const auto& kv) {
                for (const auto& d : Reg())
                    if (kv.first == d.id) return false;
                orphans += (orphans.empty() ? "" : ", ") + kv.first;
                ++orphanCount;
                return true;
            });
            if (a_detail && orphanCount)
                spdlog::info("[selftest]   {} stored result(s) belong to tests this DLL does not register (another build's), not counted: {}", orphanCount, orphans);
            int pass = 0, fail = 0, info = 0, npass = 0, nfail = 0, ninfo = 0;
            for (const auto& [id, r] : results) {
                if (id.starts_with("_")) continue;
                (r.info ? info : (r.pass ? pass : fail))++;
                if (g_thisLoad.contains(id)) (r.info ? ninfo : (r.pass ? npass : nfail))++;
            }
            std::string ids;
            std::string retired;   // retired for THIS load (the attempt budget / BLOCKED): not pending, not a result
            for (const auto& d : Reg()) {
                if (Repeat::Is(d.id) ? Repeat::Closed(d.id) : results.contains(d.id)) continue;
                if (g_retired.contains(d.id)) { retired += (retired.empty() ? "" : ", ") + std::string(d.id); continue; }
                pending.push_back(&d);
                ids += (ids.empty() ? "" : ", ") + std::string(d.id);
            }
            if (!retired.empty()) ids += std::format(" | RETIRED this load {}: {}", g_retired.size(), retired);
            int holders = 0;
            for (const auto& [fid, st] : g_followers)
                if (HasRunnerRule(st)) ++holders;
            spdlog::info("[selftest] pending ({} of {}, {}): {} | complete {}: PASS {}, FAIL {}, INFO {} | {} follower(s) "
                         "hold the 'DEV: run self-tests' rule | of those this load: PASS {}, FAIL {}, INFO {} | {}",
                         pending.size(), Reg().size(), a_why, ids.empty() ? "none" : ids, results.size(), pass, fail, info,
                         holders, npass, nfail, ninfo, Repeat::Progress());
            if (a_detail) {
                for (const auto* d : pending)
                    spdlog::info("[selftest]   pending {} ({}): needs {}", d->id, d->ref, d->needs);
                for (const auto& [id, r] : results)
                    spdlog::info("[selftest]   done {}: {} on {:08X} -- {}", id, r.info ? "INFO" : (r.pass ? "PASS" : "FAIL"), r.follower,
                                 r.evidence);
                for (const auto& m : ManualItems())
                    spdlog::info("[selftest]   MANUAL {} ({}): the DLL cannot judge it ({}). LOOK AT: {}", m.id, m.ref, m.why, m.look);
                for (const auto& [id, why] : g_retiredWhy)   // every retired test with the reason that retired it (the summary line names the ids)
                    spdlog::info("[selftest]   retired {}: {}", id, why);
            }
            std::string manual;
            for (const auto& m : ManualItems()) manual += (manual.empty() ? "" : ", ") + std::string(m.id);
            if (pending.empty()) {
                spdlog::info("[selftest] ALL DONE{}: this load PASS {}, FAIL {}, INFO {} (with stored: PASS {}, FAIL {}, INFO {}), MANUAL {} ({}){}",
                             g_retired.empty() ? "" : " THIS LOAD", npass, nfail, ninfo, pass, fail, info, ManualItems().size(),
                             manual.empty() ? "none" : manual,
                             g_retired.empty() ? std::string{} : std::format(" | RETIRED {} (they run again after the next load): {}", g_retired.size(), retired));
            }
        }

        // The runner found nothing to start on a_id and no run is active. Says WHY, once per change of the reasons: WAITING
        // while any pending test can still start on any follower, ALL RUNNABLE DONE only when none can. WORKER-ONLY.
        void ReportIdle(RE::FormID a_id) {
            std::map<std::string, int> waiting;
            std::string                blocked;
            int                        nBlocked = 0;
            {
                std::lock_guard lk(g_mx);
                for (const auto& d : Reg()) {
                    if ((Repeat::Is(d.id) ? Repeat::Closed(d.id) : g_results.contains(d.id)) || g_retired.contains(d.id)) continue;
                    const auto  it  = g_lastPre.find(d.id);
                    std::string why = it == g_lastPre.end() ? std::string("not asked yet") : it->second;
                    if (g_gateRefused.contains(d.id)) why = "refused by the spawn gate (another place or a later try)";
                    else if (g_backoff.contains({ a_id, d.id })) why = "the delay after its last try";
                    else if (why.empty()) why = "not asked yet";
                    else if (!Waits(why)) {
                        ++nBlocked;
                        blocked += (blocked.empty() ? "" : "; ") + std::string(d.id) + " (needs " + why + ")";
                        continue;
                    }
                    ++waiting[why];
                }
            }
            std::erase_if(g_idle, [](const auto& kv) { return !g_followers.contains(kv.first); });
            auto&       mine = g_idle[a_id];
            std::string key, text;
            int         n = 0;
            for (const auto& [why, count] : waiting) {
                key += why + "|";
                text += std::format("{}{} ({})", text.empty() ? "" : "; ", why, count);
                n += count;
            }
            const bool changed = key != mine.key;
            mine.key           = key;
            mine.asked         = true;
            if (n > 0) {
                g_doneSaid = false;
                if (changed) spdlog::info("[selftest] WAITING on {:08X}: {} test(s): {}", a_id, n, text);
                return;
            }
            if (g_doneSaid || nBlocked == 0) return;
            for (const auto& [fid, v] : g_idle)
                if (!v.key.empty()) return;   // another follower's tests can still start
            g_doneSaid = true;
            LogPending("nothing more can start", true);
            int pass = 0, fail = 0, info = 0;   // THIS LOAD only: stored results of earlier sessions are on LogPending's line
            {
                std::lock_guard lk(g_mx);
                for (const auto& [id, r] : g_results)
                    if (!id.starts_with("_") && g_thisLoad.contains(id)) (r.info ? info : (r.pass ? pass : fail))++;
            }
            std::string manual;
            for (const auto& m : ManualItems()) manual += (manual.empty() ? "" : ", ") + std::string(m.id);
            spdlog::info("[selftest] ALL RUNNABLE DONE: this load PASS {}, FAIL {}, MANUAL {} ({}), INFO {} | BLOCKED {}: {}", pass, fail,
                         ManualItems().size(), manual.empty() ? "none" : manual, info, nBlocked, blocked);
        }

        std::string Trim(std::string a_s) {
            const auto b = a_s.find_first_not_of(" \t\r\n");
            if (b == std::string::npos) return {};
            const auto e = a_s.find_last_not_of(" \t\r\n");
            return a_s.substr(b, e - b + 1);
        }

        // ── CARD C5c: DEV CLASS EQUIP (DEV BUILDS ONLY; Docs/SELFTEST.md "Dev class equip") ───────────────────────────────────
        // Nothing can equip a class until the board card C10, so this puts followers into classes for field tests of the C6
        // passive carriers and the H5 miss budgets. [Debug] sDevClassEquip = a comma-separated list of
        //     <follower>:<class slug>:<level>[:mastered]
        // where <follower> is the actor ref's FormID: "Plugin.esp|HEXLOCAL" (load-order independent, preferred) or a full
        // 8-digit hex FormID (this load order only). Applied ONCE per load, per entry, as soon as that follower is a live
        // managed one and the class add-on is Active(). Only the existing State.cpp writers are used (SetUnlocked,
        // ActivateClass, ApplyLevel): the dev override is SetUnlocked(old | class bit), which skips the unlock rule so any class
        // can be tested; `mastered` applies the class cap level (ApplyLevel sets the mastered bit at the cap). This WRITES MCLS
        // like a real equip, so the save carries it: dev saves only. WORKER-ONLY (called from Tick on the pump worker).
        struct DevEntry {
            std::string   raw;
            std::string   follower;   // as written, for the log
            RE::FormID    fid      = 0;
            Classes::Id   cls      = Classes::Id::Melee;
            std::uint8_t  level    = 1;
            bool          mastered = false;
            bool          done     = false;
        };
        std::vector<DevEntry> g_devEntries;
        bool                  g_devParsed         = false;
        float                 g_devWaited         = 0.0f;
        bool                  g_devWarnedWait     = false;
        bool                  g_devWarnedInactive = false;

        std::optional<RE::FormID> DevResolveFollower(const std::string& a_tok) {
            try {
                if (const auto bar = a_tok.find('|'); bar != std::string::npos) {
                    const std::string file  = Trim(a_tok.substr(0, bar));
                    const auto        local = static_cast<RE::FormID>(std::stoul(Trim(a_tok.substr(bar + 1)), nullptr, 16));
                    auto*             dh    = RE::TESDataHandler::GetSingleton();
                    const RE::FormID  id    = (dh && !file.empty()) ? dh->LookupFormID(local, file) : 0;
                    if (id) return id;
                    return std::nullopt;
                }
                const auto id = static_cast<RE::FormID>(std::stoul(a_tok, nullptr, 16));
                if (id) return id;
            } catch (...) {}
            return std::nullopt;
        }

        void DevParse(const std::string& a_text) {
            std::size_t pos = 0;
            while (pos <= a_text.size()) {
                auto end = a_text.find(',', pos);
                if (end == std::string::npos) end = a_text.size();
                const std::string raw = Trim(a_text.substr(pos, end - pos));
                pos                   = end + 1;
                if (raw.empty()) continue;
                std::vector<std::string> f;
                for (std::size_t q = 0;;) {
                    const auto c = raw.find(':', q);
                    f.push_back(Trim(raw.substr(q, c == std::string::npos ? std::string::npos : c - q)));
                    if (c == std::string::npos) break;
                    q = c + 1;
                }
                if (f.size() < 3 || f.size() > 4 || (f.size() == 4 && f[3] != "mastered")) {
                    spdlog::warn("[classes] DEV equip: cannot parse '{}' (want <follower>:<class slug>:<level>[:mastered]) -- skipped", raw);
                    continue;
                }
                DevEntry e;
                e.raw          = raw;
                e.follower     = f[0];
                const auto fid = DevResolveFollower(f[0]);
                if (!fid) {
                    spdlog::warn("[classes] DEV equip: unknown follower '{}' in '{}' (want Plugin.esp|HEXLOCAL or a full hex FormID) -- skipped", f[0], raw);
                    continue;
                }
                e.fid = *fid;
                std::string slug = f[1];
                for (auto& ch : slug) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                const auto* def = Classes::FindBySlug(slug);
                if (!def) {
                    spdlog::warn("[classes] DEV equip: unknown class '{}' in '{}' -- skipped", f[1], raw);
                    continue;
                }
                e.cls = def->id;
                const std::uint8_t cap = Classes::LevelCap(e.cls);
                int                lvl = 0;
                try {
                    std::size_t used = 0;
                    lvl              = std::stoi(f[2], &used, 10);
                    if (used != f[2].size()) lvl = 0;
                } catch (...) { lvl = 0; }
                if (cap == 0) {
                    lvl = 0;   // Dragonborn: no level; the field is accepted and ignored
                } else if (lvl < 1 || lvl > cap) {
                    spdlog::warn("[classes] DEV equip: level '{}' in '{}' is not 1..{} for {} -- skipped", f[2], raw,
                                 static_cast<int>(cap), def->slug);
                    continue;
                }
                e.level    = static_cast<std::uint8_t>(lvl);
                e.mastered = f.size() == 4;
                g_devEntries.push_back(std::move(e));
            }
        }

        void DevClassEquipTick(float a_dt) {
            if (!g_devParsed) {
                std::string text;
                {
                    std::lock_guard lk(Config::g_devClassEquipMx);
                    text = Config::g_devClassEquip;
                }
                g_devParsed = true;
                if (text.empty()) return;
                DevParse(text);
                spdlog::warn("[classes] DEV equip (dev build only): {} entr{} queued from [Debug] sDevClassEquip; each applies once this "
                             "load and writes MCLS (dev saves only)",
                             g_devEntries.size(), g_devEntries.size() == 1 ? "y" : "ies");
            }
            if (g_devEntries.empty()) return;
            bool pending = false;
            for (const auto& e : g_devEntries)
                if (!e.done) { pending = true; break; }
            if (!pending) return;
            if (!Classes::Active()) {
                if (!g_devWarnedInactive) {
                    g_devWarnedInactive = true;
                    spdlog::warn("[classes] DEV equip: the class add-on is not Active() (MFO_Classes.esl missing or bClassTree = 0) -- waiting");
                }
                return;
            }
            g_devWaited += a_dt;
            for (auto& e : g_devEntries) {
                if (e.done) continue;
                RE::NiPointer<RE::Actor> hold;
                for (const auto& h : Followers::g_active) {
                    auto p = h.get();
                    if (p && p->GetFormID() == e.fid && !p->IsDead() && !p->IsDisabled()) { hold = p; break; }
                }
                if (!hold || !g_followers.contains(e.fid) || !Followers::IsPersistableID(e.fid)) continue;   // not (yet) a live managed follower
                e.done = true;
                const Classes::ClassDef& def = Classes::Get(e.cls);
                const std::uint8_t       cap = Classes::LevelCap(e.cls);
                const std::uint8_t       lvl = (e.mastered && cap) ? cap : e.level;
                bool ok = Classes::SetUnlocked(e.fid, Classes::GetUnlocked(e.fid) | Classes::Bit(e.cls));   // the dev unlock override
                // Card C12: the REAL equip road (what the board card C10 will call), so the class's default / remembered gambit
                // tables are laid down too and a list of entries for one follower walks a class switch. Refused when already
                // equipped: fine.
                if (ok) Classes::EquipClass(e.fid, e.cls, g_followers.find(e.fid)->second, true);
                if (ok && cap) Classes::ApplyLevel(e.fid, e.cls, lvl);           // false when nothing changed: fine
                const auto prog = Classes::GetProgress(e.fid, e.cls);
                ok = ok && Classes::GetEquipped(e.fid) == static_cast<std::uint8_t>(e.cls) && (!cap || prog.level >= lvl) &&
                     (!e.mastered || !cap || (Classes::GetMastered(e.fid) & Classes::Bit(e.cls)) != 0);
                if (ok) {
                    spdlog::warn("[classes] DEV equip {:08X} ({}) -> {} L{}{} (dev build only)", e.fid, NameOf(hold.get()), def.slug,
                                 static_cast<int>(prog.level), e.mastered ? " mastered" : "");
                } else {
                    spdlog::warn("[classes] DEV equip {:08X} ({}) -> {} REFUSED (a writer refused: class add-on not Writable(), or MCLS kept "
                                 "read-only) -- '{}'",
                                 e.fid, NameOf(hold.get()), def.slug, e.raw);
                }
            }
            if (!g_devWarnedWait && g_devWaited > 60.0f) {
                for (const auto& e : g_devEntries) {
                    if (e.done) continue;
                    g_devWarnedWait = true;
                    spdlog::warn("[classes] DEV equip: {:08X} ('{}') is still not a live managed follower after 60 s -- still waiting", e.fid,
                                 e.follower);
                }
            }
        }

        // RESET (Docs/SELFTEST.md "Re-running tests"): Data/SKSE/Plugins/MFO_SelfTest.ini
        //   iResetGeneration=N   raise N above the value the save holds to clear results ONCE
        //   sResetOnly=id,id     optional: clear only these ids (empty = every result)
        // The applied generation is stored in 'MFST', so the same INI value never clears twice.
        void ApplyResetIni() {
            std::ifstream in(kIniPath, std::ios::binary);
            if (!in) return;
            std::uint32_t gen = 0;
            bool          haveGen = false;
            std::vector<std::string> only;
            std::string line;
            while (std::getline(in, line)) {
                if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF) line = line.substr(3);   // BOM
                line = Trim(line);
                if (line.empty() || line[0] == ';' || line[0] == '#' || line[0] == '[') continue;
                const auto eq = line.find('=');
                if (eq == std::string::npos) continue;
                const std::string key = Trim(line.substr(0, eq));
                std::string       val = line.substr(eq + 1);
                if (const auto sc = val.find(';'); sc != std::string::npos) val = val.substr(0, sc);   // trailing comment
                val = Trim(val);
                if (key == "iResetGeneration") {
                    try {
                        gen     = static_cast<std::uint32_t>(std::stoul(val));
                        haveGen = true;
                    } catch (...) {
                        spdlog::error("[selftest] {}: iResetGeneration '{}' is not a number -- ignored", kIniPath, val);
                    }
                } else if (key == "sResetOnly") {
                    std::size_t p = 0;
                    while (p <= val.size()) {
                        const auto c = val.find(',', p);
                        auto       id = Trim(val.substr(p, c == std::string::npos ? std::string::npos : c - p));
                        if (!id.empty()) only.push_back(std::move(id));
                        if (c == std::string::npos) break;
                        p = c + 1;
                    }
                }
            }
            if (!haveGen) return;
            std::lock_guard lk(g_mx);
            if (gen <= g_resetGeneration) return;
            std::size_t cleared = 0;
            if (only.empty()) {
                cleared = g_results.size();
                g_results.clear();
            } else {
                for (const auto& id : only) cleared += g_results.erase(id);
            }
            spdlog::info("[selftest] {}: reset generation {} -> {}: cleared {} result(s) ({})", kIniPath,
                         g_resetGeneration, gen, cleared, only.empty() ? "all" : "sResetOnly");
            g_resetGeneration = gen;
        }

        // CODE RETEST (12-07 row-order fix): the stored results of every test that files two or more temp rows were judged with the rows
        // REVERSED (SetupApply inserted each at the front, so the first requested row ended up last), so they are cleared ONCE and run again.
        // To clear another set after a later test fix: add a marker + id list the same way and call it beside this one in the afterLoad block.
        // The marker is a '_'-prefixed bookkeeping entry in g_results (persisted in MFST; LogPending skips '_' ids).
        constexpr const char*      kRetestMarkerRowOrder = "_retest.1207ro";
        constexpr std::string_view kRetestIdsRowOrder[]  = {
            "b1.heal_left_offense_right", "skooma.not_drunk_by_ai", "bound_bow.fires", "costparity.fireforget", "costparity.concentration",
            "b1a.weapon_stays_right", "buff.animated_claim_road", "aim.h5_miss_budget",
            "class.ally_buff_strength", "carrier.native_first", "carrier.pairs", "carrier.mixed_buff", "carrier.conc_rowless", "carrier.conc_self", "carrier.zero_lift",
            "carrier.capacity_neg", "carrier.deny_leftover", "carrier.attribution" };
        void ApplyCodeRetestRowOrder() {
            std::lock_guard lk(g_mx);
            if (g_results.contains(kRetestMarkerRowOrder)) return;
            std::size_t cleared = 0;
            for (const auto id : kRetestIdsRowOrder) cleared += g_results.erase(std::string(id));
            g_results[kRetestMarkerRowOrder] = { true, 0, "the multi-row tests were cleared once: their temp rows ran in reversed priority before 12-07", true };
            spdlog::info("[selftest] code retest {}: cleared {} stale result(s) of {} listed test(s); they run again on this load",
                         kRetestMarkerRowOrder, cleared, std::size(kRetestIdsRowOrder));
        }

        // CODE RETEST (12-07c driver fix round): the b1 / b1a loadout verdicts moved into the preconditions, the concentration ward counts its observed
        // animated cast, bound_bow / costparity lend the magicka they need, the carrier driver got the RETRY cap. Same shape as the row-order marker above.
        // carrier.save is a MANUAL item (not code-driven) and is left alone.
        constexpr const char*      kRetestMarker1207c = "_retest.1207c";
        constexpr std::string_view kRetestIds1207c[]  = {
            "b1.heal_left_offense_right", "b1a.weapon_stays_right", "buff.animated_claim_road", "class.ally_buff_strength",
            "bound_bow.fires", "costparity.fireforget", "costparity.concentration",
            "carrier.served", "carrier.native_first", "carrier.pairs", "carrier.mixed_buff", "carrier.conc_rowless", "carrier.conc_self", "carrier.zero_lift",
            "carrier.capacity_neg", "carrier.deny_leftover", "carrier.attribution" };
        void ApplyCodeRetest1207c() {
            std::lock_guard lk(g_mx);
            if (g_results.contains(kRetestMarker1207c)) return;
            std::size_t cleared = 0;
            for (const auto id : kRetestIds1207c) cleared += g_results.erase(std::string(id));
            g_results[kRetestMarker1207c] = { true, 0, "the 12-07c driver-fix tests were cleared once (loadout preconditions, ward cast metric, magicka lend, RETRY cap)", true };
            spdlog::info("[selftest] code retest {}: cleared {} stale result(s) of {} listed test(s); they run again on this load",
                         kRetestMarker1207c, cleared, std::size(kRetestIds1207c));
        }

        // CODE RETEST (12-07d self-test fix round): b1 / b1a (weapon-hand samples), buff.animated_claim_road (carrier copy), class.ally_buff_strength
        // (target ally, phase freshness, magicka lend) and costparity.* (combat grace) were test defects. bound_bow.fires is a real Harbinger defect (1dfcuabcr7c) and stays.
        constexpr const char*      kRetestMarker1207d = "_retest.1207d";
        constexpr std::string_view kRetestIds1207d[]  = {
            "b1.heal_left_offense_right", "b1a.weapon_stays_right", "buff.animated_claim_road", "class.ally_buff_strength",
            "costparity.fireforget", "costparity.concentration" };
        void ApplyCodeRetest1207d() {
            std::lock_guard lk(g_mx);
            if (g_results.contains(kRetestMarker1207d)) return;
            std::size_t cleared = 0;
            for (const auto id : kRetestIds1207d) cleared += g_results.erase(std::string(id));
            g_results[kRetestMarker1207d] = { true, 0, "the 12-07d test-defect fixes were cleared once (weapon-hand samples, carrier copy, ally target, combat grace)", true };
            spdlog::info("[selftest] code retest {}: cleared {} stale result(s) of {} listed test(s); they run again on this load",
                         kRetestMarker1207d, cleared, std::size(kRetestIds1207d));
        }

        // CODE RETEST (12-08 sweep): bound_bow.fires (verdict text now reports his combat controller at claim time and points at APMF.log for the warm/cold evidence) and aim.h5_miss_budget
        // (the state-3 FAIL text points at APMF.log's '[ch.29] ... NOT installed' line) changed their evidence, and the three new sweep tests (a stored
        // result of a same-named older run, if any, must not hide them). Same shape as the markers above.
        constexpr const char*      kRetestMarker1208 = "_retest.1208";
        constexpr std::string_view kRetestIds1208[]  = {
            "bound_bow.fires", "aim.h5_miss_budget",
            "fix.fortify_health_buff", "csty.dual_wield_gate", "iaus.follower_toggle" };
        void ApplyCodeRetest1208() {
            std::lock_guard lk(g_mx);
            if (g_results.contains(kRetestMarker1208)) return;
            std::size_t cleared = 0;
            for (const auto id : kRetestIds1208) cleared += g_results.erase(std::string(id));
            g_results[kRetestMarker1208] = { true, 0, "the 12-08 sweep tests were cleared once (bound_bow / aim.h5 evidence text, fortify health, dual-wield gate, IAUS toggle)", true };
            spdlog::info("[selftest] code retest {}: cleared {} stale result(s) of {} listed test(s); they run again on this load",
                         kRetestMarker1208, cleared, std::size(kRetestIds1208));
        }

        // CODE RETEST (1214b fix round): the persisted FAILs whose grading was a test / fixture defect: the fortify reader judged by display names
        // (now by its flag contract), the H5 seat another plugin took and the old-ESP rapport ability (now BLOCKED, not FAIL), the ally buff read on
        // the wrong ally with a timer-only FAIL, the ward fought against a foe that casts no spell. Same shape as the markers above.
        constexpr const char*      kRetestMarker1214b = "_retest.1214b";
        constexpr std::string_view kRetestIds1214b[]  = {
            "fix.fortify_health_buff", "aim.h5_miss_budget", "rapport.bias_abilities", "class.ally_buff_strength", "buff.animated_claim_road" };
        void ApplyCodeRetest1214b() {
            std::lock_guard lk(g_mx);
            if (g_results.contains(kRetestMarker1214b)) return;
            std::size_t cleared = 0;
            for (const auto id : kRetestIds1214b) cleared += g_results.erase(std::string(id));
            g_results[kRetestMarker1214b] = { true, 0, "the 1214b test-defect FAILs were cleared once (fortify oracle, H5 / rapport BLOCKED, ally target, ward foe)", true };
            spdlog::info("[selftest] code retest {}: cleared {} stale result(s) of {} listed test(s); they run again on this load",
                         kRetestMarker1214b, cleared, std::size(kRetestIds1214b));
        }

        // CODE RETEST (1214c, the exclusive logistics seam): the summon.count_* rows never ran under exclusive mode (the logistics service
        // returned before its rule table); logistics/Service.cpp ServiceRunRowsOnly now runs the run's own summon rows. Any stored result
        // of theirs predates that and must not hide them. Same shape as the markers above.
        constexpr const char*      kRetestMarker1214c = "_retest.1214c";
        constexpr std::string_view kRetestIds1214c[]  = { "summon.count_one_holds", "summon.count_two_oneshot", "summon.count_capped" };
        void ApplyCodeRetest1214c() {
            std::lock_guard lk(g_mx);
            if (g_results.contains(kRetestMarker1214c)) return;
            std::size_t cleared = 0;
            for (const auto id : kRetestIds1214c) cleared += g_results.erase(std::string(id));
            g_results[kRetestMarker1214c] = { true, 0, "the summon.count_* results were cleared once (their logistics rows now run under exclusive mode)", true };
            spdlog::info("[selftest] code retest {}: cleared {} stale result(s) of {} listed test(s); they run again on this load",
                         kRetestMarker1214c, cleared, std::size(kRetestIds1214c));
        }

        // CODE RETEST (field 1214c fix round): the stored FAILs whose cause was the fixture, the runner or a fixed product gap: the summon runs (the
        // magicka lend now covers the cost-parity price; no summon run beside a fight run), carrier.pairs (the parity-sized lend; the fight
        // restarted after Harbinger's no-progress drop), bound_bow.fires (the bound bow declared with one weapon hand owned; his own standing
        // weapon hold stood down when exclusive mode begins; a bow that left his hand is a RETRY). Same shape as the markers above.
        constexpr const char*      kRetestMarker1214c2 = "_retest.1214c2";
        constexpr std::string_view kRetestIds1214c2[]  = {
            "summon.count_one_holds", "summon.count_two_oneshot", "summon.count_capped", "carrier.pairs", "bound_bow.fires", "costparity.fireforget",
            // the saved FAILs whose test was out of date (t2.reposition_rules, buffpotion.resist_scores), whose judge changed since (storage.chest_roundtrip,
            // b24bf866), or whose stored result belongs to the OLD feat/anim-test strict tests and hides main's new S2 rows of the same names (c1971db0)
            "t2.reposition_rules", "buffpotion.resist_scores", "storage.chest_roundtrip",
            "strict.stand_bow", "strict.stand_melee", "strict.keep", "strict.release", "strict.free" };
        void ApplyCodeRetest1214c2() {
            std::lock_guard lk(g_mx);
            if (g_results.contains(kRetestMarker1214c2)) return;
            std::size_t cleared = 0;
            for (const auto id : kRetestIds1214c2) cleared += g_results.erase(std::string(id));
            g_results[kRetestMarker1214c2] = { true, 0, "the field-1214c fixture / runner / product-gap / stale-test FAILs were cleared once (parity lend, peaceful runs, fight restart, bound bow, stale tests, old strict rows)", true };
            spdlog::info("[selftest] code retest {}: cleared {} stale result(s) of {} listed test(s); they run again on this load",
                         kRetestMarker1214c2, cleared, std::size(kRetestIds1214c2));
        }

        // CODE RETEST (12-21 movement fix round, diag-strict-1221): the stored strict.* results predate the reach-time judging, the contact points
        // and the bow lane search, and the 1214c2 marker above is already spent on them. Same shape as the markers above.
        constexpr const char*      kRetestMarker1221 = "_retest.1221";
        constexpr std::string_view kRetestIds1221[]  = {
            "strict.stand_bow", "strict.stand_melee", "strict.keep", "strict.release", "strict.free" };
        void ApplyCodeRetest1221() {
            std::lock_guard lk(g_mx);
            if (g_results.contains(kRetestMarker1221)) return;
            std::size_t cleared = 0;
            for (const auto id : kRetestIds1221) cleared += g_results.erase(std::string(id));
            g_results[kRetestMarker1221] = { true, 0, "the strict.* results were cleared once (their judging, contact points and lane search changed)", true };
            spdlog::info("[selftest] code retest {}: cleared {} stale result(s) of {} listed test(s); they run again on this load",
                         kRetestMarker1221, cleared, std::size(kRetestIds1221));
        }

        // CODE RETEST (12-23 bow fix + judge change, review-bow-judges): the stored bound_bow FAILs predate the fix that keeps a conjured bow,
        // and run.* is now judged by the owner's near rule. strict.* are repeated tests and run every load anyway. Same shape as the markers above.
        constexpr const char*      kRetestMarker1223 = "_retest.1223";
        constexpr std::string_view kRetestIds1223[]  = {
            "bound_bow.held_hand", "bound_bow.fires", "run.backoff", "run.backoff_order", "run.bash", "run.flee", "run.flee_order", "run.ground",
            "run.hide", "run.hide_order", "run.step" };
        void ApplyCodeRetest1223() {
            std::lock_guard lk(g_mx);
            if (g_results.contains(kRetestMarker1223)) return;
            std::size_t cleared = 0;
            for (const auto id : kRetestIds1223) cleared += g_results.erase(std::string(id));
            g_results[kRetestMarker1223] = { true, 0, "the bound_bow and run.* results were cleared once (conjured bow fix, near-rule judging)", true };
            spdlog::info("[selftest] code retest {}: cleared {} stale result(s) of {} listed test(s); they run again on this load",
                         kRetestMarker1223, cleared, std::size(kRetestIds1223));
        }

        // CODE RETEST (12-29, MFO-B1192, review-magicka-share F1): magicka.direct's stored INFO ("MEASURED ... SKIPPED") is from before it judged
        // the total. Same shape as the markers above.
        constexpr const char*      kRetestMarker1229 = "_retest.1229";
        constexpr std::string_view kRetestIds1229[]  = { "magicka.direct" };
        void ApplyCodeRetest1229() {
            std::lock_guard lk(g_mx);
            if (g_results.contains(kRetestMarker1229)) return;
            std::size_t cleared = 0;
            for (const auto id : kRetestIds1229) cleared += g_results.erase(std::string(id));
            g_results[kRetestMarker1229] = { true, 0, "the magicka.direct result was cleared once (it now judges the total paid)", true };
            spdlog::info("[selftest] code retest {}: cleared {} stale result(s) of {} listed test(s); they run again on this load",
                         kRetestMarker1229, cleared, std::size(kRetestIds1229));
        }

        // CODE RETEST (12-30): magicka.direct's stored FAIL came from the test itself (its heal streams were released as heal-full before the
        // engine's channel ran a frame). Same shape as the markers above.
        constexpr const char*      kRetestMarker1230 = "_retest.1230";
        constexpr std::string_view kRetestIds1230[]  = { "magicka.direct" };
        void ApplyCodeRetest1230() {
            std::lock_guard lk(g_mx);
            if (g_results.contains(kRetestMarker1230)) return;
            std::size_t cleared = 0;
            for (const auto id : kRetestIds1230) cleared += g_results.erase(std::string(id));
            g_results[kRetestMarker1230] = { true, 0, "the magicka.direct result was cleared once (the test now holds a live channel)", true };
            spdlog::info("[selftest] code retest {}: cleared {} stale result(s) of {} listed test(s); they run again on this load",
                         kRetestMarker1230, cleared, std::size(kRetestIds1230));
        }

        // RETIRE a test for this load (the attempt budget, Step::Blocked, or a test the runner can see cannot work here). One WARN line,
        // distinct word, the last reason in it; nothing persisted (the next load tries it again). WORKER-ONLY.
        void Retire(const TestDef* a_def, RE::FormID a_id, const char* a_word, const std::string& a_why) {
            Repeat::Give(a_def->id, std::string(a_word) + ": " + a_why);
            g_retired.insert(a_def->id);
            g_retiredWhy[a_def->id] = std::format("{} on {:08X}: {}", a_word, a_id, a_why);
            spdlog::warn("[selftest] {} {} {:08X} (retired for THIS LOAD, not persisted; it runs again after the next load): {} | attempts this load {} of {}, "
                         "gate refusals {} of {} in a row ({} of {} in all)", a_word, a_def->id, a_id, a_why, g_attempts[a_def->id], kAttemptCap, g_refusals[a_def->id].row,
                         Calc::kRefusalRow, g_refusals[a_def->id].total, Calc::kRefusalAll);
        }

        // One end for every way a run stops. a_complete = PASS / FAIL / INFO (persisted); else RETRY / ABORT.
        // EVERY end tears the run's setup down first (rows, class state, probes), then removes its fixtures / spawn / damage.
        // THE ATTEMPT BUDGET lives here and only here, so every test, current and future, inherits it without opting in: every non-complete
        // end counts. a_countRetry = false marks a t=0 spawn-gate refusal (the bystander / essential gate, Fixtures.cpp "refused, ..."): it is
        // about WHERE the follower stands, so it counts toward its own budget (Calc::Refusals), not kAttemptCap. Step::Blocked retires at once.
        void Finish(RE::FormID a_id, Run& a_run, const Step& a_stepIn, const char* a_word, bool a_error = false,
                    std::chrono::seconds a_backoff = std::chrono::seconds(30), bool a_countRetry = true) {
            const Step& a_step = a_stepIn;
            const auto* d    = a_run.def;
            const bool  done = a_step.v == Verdict::Pass || a_step.v == Verdict::Fail || a_step.v == Verdict::Info;
            // the budget, decided before the line so the retire WARN follows its RETRY / ABORT line
            const char* retireWord = nullptr;
            std::string retireWhy;
            if (!done) {
                const int  n      = a_countRetry ? ++g_attempts[d->id] : 0;
                const bool closed = !a_countRetry && Calc::Refused(g_refusals[d->id]);
                if (a_step.blocked) {
                    retireWord = "BLOCKED";
                    retireWhy  = std::format("the test cannot run in this game / load order: {}", a_step.evidence);
                } else if (a_countRetry && n >= kAttemptCap && !Repeat::Is(d->id)) {   // a repeat has its own limits (Repeat.cpp)
                    retireWord = "RETIRED";
                    retireWhy  = std::format("{} non-complete end(s) this load (cap {}); last: {} {}", n, kAttemptCap, a_word, a_step.evidence);
                } else if (closed) {
                    retireWord = "RETIRED";
                    retireWhy  = std::format("refused by the spawn gate {} time(s) in a row (cap {}), {} this load (cap {}); last: {}", g_refusals[d->id].row,
                                             Calc::kRefusalRow, g_refusals[d->id].total, Calc::kRefusalAll, a_step.evidence);
                }
            }
            auto*       a    = RE::TESForm::LookupByID<RE::Actor>(a_id);
            const auto  line = std::format("[selftest] {} {} {:08X} '{}' t={:.1f}s: {}{}", a_word, d->id, a_id,
                                           NameOf(a), a_run.elapsed, a_step.evidence,
                                           a_run.fixtureNote.empty() ? std::string{}
                                                                     : " | setup: " + a_run.fixtureNote);
            if (a_error) spdlog::error("{}", line);
            else spdlog::info("{}", line);
            if (a_run.spawnRun && a_run.req.spawn.holdAliveHealth > 0.0f) {   // proof the lend held: the foe's health at the verdict (one line)
                RE::FormID fid = 0;
                {
                    std::lock_guard lk(g_mx);
                    if (auto k = g_spawnRef.find(a_run.token); k != g_spawnRef.end()) fid = k->second;
                }
                if (auto* h = fid ? RE::TESForm::LookupByID<RE::Actor>(fid) : nullptr; h && h->AsActorValueOwner()) {
                    auto* avo = h->AsActorValueOwner();
                    spdlog::info("[selftest] {} verdict: foe {:08X} health {:.0f} of {:.0f} (lent +{:.0f}, dead {})", d->id, fid,
                                 avo->GetActorValue(RE::ActorValue::kHealth),
                                 avo->GetPermanentActorValue(RE::ActorValue::kHealth) +
                                     h->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kHealth),
                                 a_run.req.spawn.holdAliveHealth, h->IsDead() ? "yes" : "no");
                } else {
                    spdlog::info("[selftest] {} verdict: spawned foe {:08X} is gone (respawns used {})", d->id, fid, a_run.req.spawn.respawns - a_run.respawnsLeft);
                }
            }
            if (d->teardown) d->teardown(a_id, a_run.s);   // TestDef::teardown: what the test changed outside the ledger, on every end; BEFORE the setup teardown (SelfTest_internal.h)
            {
                auto rec = g_followers.find(a_id);
                SetupTeardown(a_id, rec == g_followers.end() ? nullptr : &rec->second, a_run.token, a_run.setup, d->id);
            }
            IntruderForget(a_id);
            APMFBridge::DevClearCarriers(a_id);   // M-C0: a carrier wish never outlives its run (TestsCarrier.cpp)
            {
                std::lock_guard lk(g_mx);
                if (done) g_results[d->id] = { a_step.v != Verdict::Fail, a_id, a_step.evidence, a_step.v == Verdict::Info };
                if (done) g_thisLoad.insert(d->id);
                g_acks.erase(a_run.token);
                g_spawnRef.erase(a_run.token);
                g_spawnMore.erase(a_run.token);
            }
            PostFixtureCleanup(a_run.token, d->id);
            if (a_step.v == Verdict::Info && a_step.evidence.starts_with("SKIP: NOT SERVED")) Repeat::Give(d->id, a_step.evidence);
            if (a_countRetry) Repeat::Ended(d->id, a_run.elapsed);
            else Repeat::Refused(d->id);   // a spawn-gate refusal is about the place: its own budget closes the test, not the run limit
            if (retireWord) {
                Retire(d, a_id, retireWord, retireWhy);
                LogPending(std::format("after {} was retired", d->id).c_str(), false);
            } else if (done) LogPending(std::format("after {}", d->id).c_str(), false);
            else g_backoff[{ a_id, d->id }] = Clock::now() + a_backoff;
        }

        void ServiceFollower(RE::Actor* a, RE::FormID a_id, FollowerState& a_st, float a_dt, bool a_blockStarts) {
            bool       inCombat = a->IsInCombat();   // a spawn run may raise it for the grace window below
            auto       it       = g_runs.find(a_id);
            if (it == g_runs.end()) {
                if (a_blockStarts) return;
                for (const auto& [fid, rr] : g_runs)   // a QUIET run is active: nothing else starts or spawns until it ends
                    if (rr.def->quiet) return;
                auto& wait = g_pick[a_id];
                wait -= a_dt;
                if (wait > 0.0f) return;
                wait = kPickEverySec;
                const auto now = Clock::now();
                // NO STARVATION (1214b): fewest attempts this load first (ends of every kind + gate refusals), registry order inside a tie, so a
                // test that has never run always goes before a re-try of one that has.
                std::vector<const TestDef*> order;
                order.reserve(Reg().size());
                for (const auto& d : Reg()) order.push_back(&d);
                const auto tries = [](const TestDef* t) {
                    const auto a = g_attempts.find(t->id);
                    const auto f = g_refusals.find(t->id);
                    return (a == g_attempts.end() ? 0 : a->second) + (f == g_refusals.end() ? 0 : f->second.total);
                };
                // The measuring session (MeasureStats.h PickRank): the census, the hiding tests, then the repeated tests round by round.
                std::stable_sort(order.begin(), order.end(), [&](const TestDef* x, const TestDef* y) {
                    const int rx = Repeat::Rank(x->id), ry = Repeat::Rank(y->id);
                    return rx != ry ? rx < ry : tries(x) < tries(y);
                });
                // SPREAD the repeats over the followers: the one with more of them waits (at most kYieldMax picks) while another rule
                // holder has no run.
                bool yield = false;
                for (const auto& [fid, n] : g_repeatRuns)
                    yield = yield || (fid != a_id && !g_runs.contains(fid) && g_pick.contains(fid) && n < g_repeatRuns[a_id]);
                for (const auto& [fid, t] : g_pick)
                    yield = yield || (fid != a_id && !g_runs.contains(fid) && !g_repeatRuns.contains(fid) && g_repeatRuns[a_id] > 0);
                if (!yield) g_yields[a_id] = 0;
                else if (++g_yields[a_id] > kYieldMax) yield = false;
                for (const TestDef* dp : order) {
                    const TestDef& d = *dp;
                    {
                        std::lock_guard lk(g_mx);
                        if ((!Repeat::Is(d.id) && g_results.contains(d.id)) || g_retired.contains(d.id)) continue;
                    }
                    if (Repeat::Is(d.id) && (yield || Repeat::Closed(d.id))) continue;
                    bool claimed = false;
                    for (const auto& [fid, r] : g_runs)
                        if (r.def == &d) { claimed = true; break; }
                    if (claimed) continue;
                    if (auto b = g_backoff.find({ a_id, d.id }); b != g_backoff.end()) {
                        if (now < b->second) continue;
                        g_backoff.erase(b);
                    }
                    Scratch s;
                    Ctx     c{ a, a_id, &a_st, inCombat, 0.0f, d.timeoutSec, now, g_seen[a_id], &s };
                    if (d.quiet && !g_runs.empty()) {   // needs a runner with no other run: hold new starts while it would otherwise be ready
                        if (!(d.precondition ? d.precondition(c) : nullptr)) g_quietHoldUntil = now + kQuietHoldSec;
                        g_lastPre[d.id] = "waiting for the runner to be quiet (no other test running)";
                        continue;
                    }
                    if (!d.quiet && now < g_quietHoldUntil) { g_lastPre[d.id] = "held: a quiet-window test is waiting for the runner to drain"; continue; }
                    const char* why = d.precondition ? d.precondition(c) : nullptr;
                    g_lastPre[d.id] = why ? why : "";
                    if (why) continue;
                    Run r;
                    r.def       = &d;
                    r.token     = g_nextToken++;
                    r.startedAt = now;
                    FixtureRequest req;
                    if (d.fixtures) d.fixtures(c, req);
                    // REACHABILITY GUARD (1214b summon.count_*: "the row never cast in 60 s", x13): any temp row puts him in EXCLUSIVE mode, and
                    // exclusive mode runs ONLY the run's own logistics rows whose action is a SUMMON CAST (logistics/Service.cpp
                    // ServiceRunRowsOnly, called from the ExclusiveActive gate; every other logistics action stays suppressed with the rest of
                    // the service). A test asking for any other temp LOGISTICS row would only burn its window: it is BLOCKED at once (nothing
                    // applied). This predicate and ServiceRunRowsOnly's describe the same set. Catches future tests too.
                    if (std::any_of(req.rows.begin(), req.rows.end(), [](const TempRow& t) {
                            if (t.table != Table::Logistics) return false;
                            const bool cast = t.act == Vocab::kActCastSelf || t.act == Vocab::kActCastTarget || t.act == Vocab::kActCastPlayer;
                            auto*      sp   = cast ? RE::TESForm::LookupByID<RE::SpellItem>(t.form) : nullptr;
                            return !sp || !Actuation::IsSummonSpell(sp);
                        })) {
                        g_lastPre[d.id] = "a temp LOGISTICS row that is not a summon cast is unreachable under exclusive mode (logistics/Service.cpp)";
                        Retire(&d, a_id, "BLOCKED",
                               "it asks for a temp LOGISTICS row whose action is not a summon cast, and exclusive mode (any temp row) runs only the "
                               "run's own summon-cast logistics rows (logistics/Service.cpp ServiceRunRowsOnly), so the row can never fire; nothing "
                               "was applied. Extend ServiceRunRowsOnly and this guard together to run another action");
                        continue;
                    }
                    if (NeedsPeace(d, req) && req.spawn.on) {   // review F4 of 69fd1931: a peaceful test that asks for a fight contradicts itself
                        g_lastPre[d.id] = "a peaceful (out-of-combat) test that asks for a spawned fight";
                        Retire(&d, a_id, "BLOCKED",
                               "it is a peaceful test (TestDef::peace, a summon spec or a temp logistics row: judged out of combat) and its fixtures "
                               "ask for a spawned fight, which puts the whole party in combat; nothing was applied. Drop one of the two");
                        continue;
                    }
                    if (!req.spawn.natural) req.spawn.holdAliveHealth = HoldAliveHealthFor(!req.rows.empty(), d.timeoutSec);   // finite lend, only in exclusive mode
                    if (req.spawn.on) {   // ONE spawn-using run at a time, globally: a second waits (this test is tried again next pass)
                        bool other = false;
                        for (const auto& [fid, rr] : g_runs) other = other || rr.spawnRun || (rr.def && NeedsPeace(*rr.def, rr.req));   // nor beside a peaceful run (1214c)
                        if (other) continue;
                    }
                    if (NeedsPeace(d, req)) {   // field 1214c: an out-of-combat run waits while any fight (spawn) run is active
                        bool fight = false;
                        for (const auto& [fid, rr] : g_runs) fight = fight || rr.spawnRun;
                        if (fight) continue;   // not a missing input: g_lastPre keeps the precondition answer (the ALL RUNNABLE DONE line reads it)
                    }
                    r.s = std::move(s);
                    r.spawnRun     = req.spawn.on;
                    r.respawnsLeft = req.spawn.on ? req.spawn.respawns : 0;
                    r.graceUntil   = kSpawnGraceSec;
                    spdlog::info("[selftest] START {} ({}) on {:08X} '{}': timeout {:.0f}s, setup asked: {} item(s), {} spell(s), {} temp row(s), "
                                 "class snapshot {}, hostile {}{}, probes {:#x}",
                                 d.id, d.ref, a_id, NameOf(a), d.timeoutSec, req.items.size(), req.spells.size(), req.rows.size(),
                                 req.cls.snapshot ? "yes" : "no", req.spawn.on ? "yes" : "no",
                                 req.spawn.hurtPct > 0 ? std::format(" (follower hurt {:.0f}%)", req.spawn.hurtPct) : std::string{}, req.probes);
                    Repeat::Started(d.id);
                    if (Repeat::Is(d.id)) ++g_repeatRuns[a_id];
                    r.req = req;
                    if (req.items.empty() && req.spells.empty() && !req.spawn.on && req.spawn.hurtPct <= 0.0f && !req.summon.on) {
                        r.fixturesReady = true;
                        SetupApply(a_id, a_st, r.token, r.req, r.setup);
                        r.setupApplied = true;
                    } else {
                        PostFixtureAdd(r.token, d.id, a_id, std::move(req));
                    }
                    g_runs.emplace(a_id, std::move(r));
                    return;
                }
                if (g_runs.empty()) ReportIdle(a_id);   // nothing started this pass: say why
                return;
            }

            Run& r = it->second;
            if (!r.fixturesReady) {
                r.fixtureWait += a_dt;
                std::optional<FixtureAck> ack;
                {
                    std::lock_guard lk(g_mx);
                    if (auto k = g_acks.find(r.token); k != g_acks.end()) {
                        ack = std::move(k->second);
                        g_acks.erase(k);
                    }
                }
                if (ack && !ack->ok && ack->refuse) {
                    g_gateRefused.insert(r.def->id);
                    Finish(a_id, r, Step::Retry("not run: " + ack->note), "RETRY", false, std::chrono::seconds(120), false);
                    g_runs.erase(it);
                    return;
                }
                if (ack && !ack->ok) {
                    Finish(a_id, r, Step::Retry("fixtures FAILED: " + ack->note), "ABORT", true);
                    g_runs.erase(it);
                    return;
                }
                if (ack) {
                    g_gateRefused.erase(r.def->id);
                    Calc::RunBegan(g_refusals[r.def->id]);
                    r.fixturesReady = true;
                    r.fixtureNote   = ack->note;
                    r.startedAt     = Clock::now();
                    spdlog::info("[selftest] fixtures for {} on {:08X}: {}", r.def->id, a_id, r.fixtureNote);
                    SetupApply(a_id, a_st, r.token, r.req, r.setup);
                    r.setupApplied = true;
                } else if (r.fixtureWait > kFixtureWaitSec) {
                    Finish(a_id, r,
                           Step::Retry(std::format("fixtures not applied within {:.0f}s (is the main-thread pump "
                                                   "running?)",
                                                   kFixtureWaitSec)),
                           "ABORT", true);
                    g_runs.erase(it);
                }
                return;
            }

            if (r.spawnRun) {   // INTRUDER WATCH (Intruder.cpp, marth 2026-12-08): another actor in the fight stops the fight and holds the run
                RE::FormID foeId = 0;
                {
                    std::lock_guard lk(g_mx);
                    if (auto k = g_spawnRef.find(r.token); k != g_spawnRef.end()) foeId = k->second;
                }
                IntruderTick(a_id, r.token, foeId, r.def->id);   // rate-limited; the work is posted to the main thread
                if (IntruderTakeResumed(a_id, r.token)) r.graceUntil = r.elapsed + 8.0f;   // the main thread re-engaged the foe: a fresh walk-up grace
                float heldSec = 0.0f;
                if (IntruderHeld(a_id, r.token, heldSec)) {   // clock and steps paused
                    if (heldSec >= r.def->timeoutSec) {
                        Finish(a_id, r,
                               Step::RetryCant(std::format("intruder {} held the test {:.0f} s (the test's own timeout): the fight was never clear of an unintended combatant",
                                                           IntruderNote(a_id), heldSec)),
                               "RETRY");
                        g_runs.erase(it);
                    }
                    return;
                }
            }
            r.elapsed += a_dt;
            r.sinceStep += a_dt;
            RE::Actor* hostile = nullptr;
            if (r.spawnRun) {
                RE::FormID fid = 0;
                {
                    std::lock_guard lk(g_mx);
                    if (auto k = g_spawnRef.find(r.token); k != g_spawnRef.end()) fid = k->second;
                }
                if (auto* h = fid ? RE::TESForm::LookupByID<RE::Actor>(fid) : nullptr;
                    h && !h->IsDead() && !h->IsDisabled() && h->GetBaseObject() && h->GetBaseObject()->GetFormID() == VanillaForm(r.req.spawn.baseLocal))
                    hostile = h;   // identity: the spawned base, not whatever now holds the id
                // the hostile died while the test still runs: another one (bounded), and a fresh grace while it walks up
                if (!hostile && r.respawnsLeft > 0 && r.elapsed >= r.graceUntil && r.setupApplied) {
                    --r.respawnsLeft;
                    r.graceUntil = r.elapsed + 8.0f;
                    spdlog::info("[selftest] {} on {:08X}: the hostile is gone -- respawning ({} respawn(s) left after this)", r.def->id, a_id,
                                 r.respawnsLeft);
                    PostRespawn(r.token, r.def->id, a_id, r.req.spawn);
                    return;
                }
                if (inCombat) r.everInCombat = true;
                // THE FIGHT FIXTURE KEPT ALIVE (kReengage*, above; field 1214c). After the fight began and outside any grace: out of combat
                // with the foe alive is held as "still in the fight" for kReengageAfterSec (so no step reads a flap as an end), then the fight is
                // started again (main thread, both ways) with a short grace. After kReengageMax restarts the end stands and the test judges it.
                if (r.everInCombat && hostile && r.setupApplied && r.elapsed >= r.graceUntil && !r.req.spawn.natural) {
                    if (inCombat) {
                        r.outSince = -1.0f;
                    } else if (r.reengages < kReengageMax) {
                        if (r.outSince < 0.0f) r.outSince = r.elapsed;
                        if (r.elapsed - r.outSince >= kReengageAfterSec) {
                            ++r.reengages;
                            r.outSince   = -1.0f;
                            r.graceUntil = r.elapsed + kReengageGraceSec;
                            spdlog::info("[selftest] {} on {:08X}: he left the fight with the foe {:08X} alive at t={:.1f}s (Harbinger's held-engagement "
                                         "drop, or the engine) -- the runner starts it again, both ways (restart {} of {})",
                                         r.def->id, a_id, hostile->GetFormID(), r.elapsed, r.reengages, kReengageMax);
                            MainThread::Post([fol = a_id, foe = hostile->GetFormID()]() {
                                auto* f = RE::TESForm::LookupByID<RE::Actor>(fol);
                                auto* h = RE::TESForm::LookupByID<RE::Actor>(foe);
                                if (!f || !h || f->IsDead() || h->IsDead() || h->IsDisabled()) return;
                                StartFoeCombat(h, f);   // the runner's own fight start (Fixtures.cpp), the seat-verified StartCombat both ways
                            });
                        }
                        inCombat = true;   // held as in the fight until the restart (or the cap)
                    }
                }
                // THE FIGHT NEVER STARTED (1214b: 40 RETRYs read "the fight ended" at t=20 s with the foe at full lent health; the follower was
                // never in combat). The runner starts the fight both ways (Fixtures.cpp SpawnHostile), so a follower still out of combat when
                // the walk-up grace ends is a FIXTURE failure, judged here for every spawn run before step() can misread it as "the fight ended".
                if (!r.everInCombat && r.setupApplied && r.elapsed >= r.graceUntil) {
                    Finish(a_id, r,
                           Step::Retry(std::format("FIXTURE: the follower never entered combat with the spawned foe in {:.0f} s (foe {}; the runner "
                                                   "issued StartCombat both ways at the spawn): nothing the test watches could happen, so nothing was judged",
                                                   r.elapsed, hostile ? std::format("{:08X} alive", hostile->GetFormID()) : std::string("gone"))),
                           "RETRY");
                    g_runs.erase(it);
                    return;
                }
                if (!inCombat && r.elapsed < r.graceUntil) inCombat = true;   // the hostile is still walking up: the fight has not begun, not ended
            }
            Ctx c{ a, a_id, &a_st, inCombat, r.elapsed, r.def->timeoutSec, r.startedAt, g_seen[a_id], &r.s,
                   hostile, r.respawnsLeft, r.spawnRun, r.everInCombat, r.token };
            if (r.elapsed >= r.def->timeoutSec) {
                Step s = r.def->onTimeout ? r.def->onTimeout(c) : Step{};
                if (s.v == Verdict::Running)   // no onTimeout: a timer alone is never a FAIL (Docs/SELFTEST.md section 2); it counts toward the budget
                    s = Step::Retry(std::format("no verdict within the timeout ({:.0f}s){}", r.def->timeoutSec,
                                                r.s.note.empty() ? std::string{} : ": " + r.s.note));
                Finish(a_id, r, s, WordOf(s.v));
                g_runs.erase(it);
                return;
            }
            if (r.sinceStep < kStepEverySec) return;
            r.sinceStep = 0.0f;
            if (r.setup.manaKeepFull) PostManaTopUp(a_id);   // 86e3e89w7 S1: a summon run's Magicka, kept full (main thread)
            const Step s = r.def->step(c);
            if (s.v == Verdict::Running) return;
            Finish(a_id, r, s, WordOf(s.v));
            g_runs.erase(it);
        }
    }

    // ── registry ─────────────────────────────────────────────────────────────────────────────────
    void Register(const TestDef& a_def) {
        for (const auto& d : Reg()) {
            if (std::string_view(d.id) == a_def.id) {
                spdlog::error("[selftest] duplicate test id '{}' -- second registration ignored", a_def.id);
                return;
            }
        }
        if (!a_def.step) {
            spdlog::error("[selftest] test '{}' has no step() -- not registered", a_def.id);
            return;
        }
        // DEV-TIME GUARD (Docs/SELFTEST.md section 8 "Test-authoring rules"): every attempt must end on its own, so the run's timeout is the
        // one bound the runner relies on. A test without a finite one in (0, kMaxTimeoutSec] is refused here, at the first pump tick of a
        // dev build, not discovered in a field round.
        if (!(a_def.timeoutSec > 0.0f) || a_def.timeoutSec > kMaxTimeoutSec) {
            spdlog::error("[selftest] test '{}' has timeout {:.1f}s (must be finite, > 0 and <= {:.0f}s) -- not registered", a_def.id, a_def.timeoutSec,
                          kMaxTimeoutSec);
            return;
        }
        if (!a_def.ref || !a_def.needs || !*a_def.needs) {
            spdlog::error("[selftest] test '{}' has no ref / needs text (the pending list must say what it needs) -- not registered", a_def.id);
            return;
        }
        // DEV-TIME GUARD (review F4 of 69fd1931, Docs/SELFTEST.md 8.1): a test whose needs text says it runs "out of combat" must DECLARE
        // peace (TestDef::peace / Peaceful()), or the runner may start it beside a fight run and the fight burns its attempt budget.
        if (!a_def.peace && std::string_view(a_def.needs).find("out of combat") != std::string_view::npos) {
            spdlog::error("[selftest] test '{}' says 'out of combat' in its needs text but does not declare peace (Register(Peaceful({{...}})), "
                          "TestDef::peace) -- not registered", a_def.id);
            return;
        }
        Reg().push_back(a_def);
    }
    const std::vector<TestDef>& Registry() { return Reg(); }

    // ── read helpers ─────────────────────────────────────────────────────────────────────────────
    std::int32_t CountItem(RE::Actor* a_actor, RE::FormID a_form) {
        if (!a_actor || !a_form) return 0;
        auto* obj = RE::TESForm::LookupByID<RE::TESBoundObject>(a_form);
        if (!obj) return 0;
        return InvSnap::Items(a_actor).Count(obj);   // INVARIANTS #84: the main-built snapshot on the worker (not yet = 0: a step polls again)
    }

    RE::FormID VanillaForm(RE::FormID a_localID) {
        auto* dh = RE::TESDataHandler::GetSingleton();
        return dh ? dh->LookupFormID(a_localID, "Skyrim.esm") : 0;
    }

    std::string FormName(RE::FormID a_form) {
        auto*       f = a_form ? RE::TESForm::LookupByID(a_form) : nullptr;
        const char* n = f ? f->GetName() : nullptr;
        return (n && *n) ? std::string(n) : std::format("{:08X}", a_form);
    }

    // ── public ───────────────────────────────────────────────────────────────────────────────────
    void Tick() {
        if (!g_registered) {
            g_registered = true;
            RegisterAll();
            spdlog::warn("[selftest] DEV SELF-TEST BUILD (MFO_DEV_SELFTEST): {} test(s) registered. Never ship this "
                         "DLL.",
                         Reg().size());
        }
        RegisterSinks();   // posted once (retried every 5 s until live; a revert can drop the Post)
        Measure::Tick();   // the per-frame measuring closure (posted again after a load)
        const auto now = Clock::now();
        float      dt  = g_last.time_since_epoch().count() != 0
                             ? std::chrono::duration<float>(now - g_last).count()
                             : 0.0f;
        g_last         = now;
        dt             = std::clamp(dt, 0.0f, 0.5f);   // a load screen / hitch never jumps a timeout

        if (auto* ui = RE::UI::GetSingleton(); ui && ui->GameIsPaused()) return;   // run time frozen

        bool afterLoad = false;
        bool orphans   = false;
        bool postOrphans = false;
        {
            std::lock_guard lk(g_mx);
            afterLoad   = g_afterLoad;
            g_afterLoad = false;
            for (const auto& f : g_ledger)
                if (f.token == 0) { orphans = true; break; }
            if (g_classOrphans.load()) orphans = true;   // a class restore point from an interrupted run: no test starts until it is applied
            g_orphanWait -= dt;
            if (orphans && !g_orphanCleanupInFlight && g_orphanWait <= 0.0f) {
                g_orphanCleanupInFlight = true;
                g_orphanWait            = kOrphanRetrySec;
                postOrphans             = true;
            }
        }
        if (afterLoad) {
            ApplyResetIni();
            ApplyCodeRetestRowOrder();
            ApplyCodeRetest1207d();
            ApplyCodeRetest1208();
            ApplyCodeRetest1214b();
            ApplyCodeRetest1214c();
            ApplyCodeRetest1214c2();
            ApplyCodeRetest1221();
            ApplyCodeRetest1223();
            ApplyCodeRetest1229();
            ApplyCodeRetest1230();
            ApplyCodeRetest1207c();   // to add another one-shot retest: a marker + id list like these two, called here
            LogPending("after load", true);
        }
        if (postOrphans) {
            spdlog::info("[selftest] removing fixture(s) a test added before this save was made (the test was "
                         "interrupted); no test starts until they are gone");
            PostFixtureCleanup(0, "left by an interrupted test");
        }

        if (g_classOrphans.load()) {   // WORKER; retried every 30 s while it fails (the writers refuse until the class add-on is Writable)
            g_classWait -= dt;
            if (g_classWait <= 0.0f) {
                g_classWait = kOrphanRetrySec;
                RestoreOrphanClassSnaps();
            }
        }

        DevClassEquipTick(dt);   // card C5c
        LightTick(dt);           // F5-R1: [light-follow], one line per follower, place and three hours of the day
        StrictTick(dt);          // M-1 S2: the strict rows' per-tick sampler (an attack edge lasts well under the 0.5 s step), before the followers are served
        StrictOrdersTick(dt);    // M-1 S3: the order rows, the same way
        RunsTick(dt);
        EquipTick(dt);
        Repeat::Tick(dt, !g_runs.empty());   // the session's progress and on-screen messages
        if (auto* pc = RE::PlayerCharacter::GetSingleton()) StrictKit::TrailSample(pc, dt);   // M-1 S3: the trail the order rows pick points from

        std::unordered_set<RE::FormID> live;
        for (const auto& h : Followers::g_active) {
            auto  ptr = h.get();
            auto* a   = ptr.get();
            if (!a || a->IsDead() || a->IsDisabled()) continue;
            const RE::FormID id = a->GetFormID();
            g_seen[id] += dt;
            if (!Followers::IsPersistableID(id)) continue;   // #9: never fixture a runtime actor
            auto rec = g_followers.find(id);
            if (rec == g_followers.end() || !rec->second.mfoEnabled || !HasRunnerRule(rec->second)) continue;
            live.insert(id);
            Measure::SessionOn();   // the player is kept alive from here on (the session is unattended)
            StrictKit::TrailSample(a, dt);
            ServiceFollower(a, id, rec->second, dt, orphans);
        }
        for (auto it = g_runs.begin(); it != g_runs.end();) {
            if (live.contains(it->first)) { ++it; continue; }
            Finish(it->first, it->second,
                   Step::Retry("the follower left the party, died, or lost the 'DEV: run self-tests' rule"), "ABORT");
            it = g_runs.erase(it);
        }
    }

    namespace { bool g_worldReplacing = false; }   // set only inside ClearAll (pump stopped)
    bool WorldReplacing() { return g_worldReplacing; }

    void ClearAll() {
        // The world is being replaced (load / revert): no engine write, no table to edit (g_followers is reset too). A test's teardown may
        // still release its stale Harbinger handles (a harmless no-op on a claim Harbinger no longer has). What OUTLIVES a load is a probe
        // flag or switch set in memory: put it back before the runs are forgotten.
        g_worldReplacing = true;
        for (auto& [fid, r] : g_runs) {
            if (r.setup.probes & kProbeAim) Config::g_aimProbe.store(r.setup.probePrev[0]);
            if (r.setup.substrateOff) {   // 86e3e89w7 S1: a summon run's in-memory switch
                Config::g_substrateCasts.store(r.setup.substratePrev);
                spdlog::info("[selftest] load / revert: bSubstrateCasts restored to {} (a summon run was in flight)", r.setup.substratePrev ? "on" : "off");
            }
            // F2: a test's own teardown puts back what OUTLIVES a load (bRapportBias, bClassInfo, the rank override). The checks' teardowns only
            // store atomics / erase a selftest map (idempotent, no g_followers, no engine call; none writes a co-saved field), so they are safe while the world is replaced.
            if (r.def && r.def->teardown) r.def->teardown(fid, r.s);
        }
        g_worldReplacing = false;
        RestoreSummonSlotNow("load / revert");   // 86e3e89w7 S1: the process-wide GMST lift (GMSTs are not in the save)
        ClearRapportRankOverrides();
        ClearIausCombatOverrides();
        IntruderForget(0);
        g_runs.clear();
        g_quietHoldUntil = {};
        g_thisLoad.clear();
        g_repeatRuns.clear();
        g_yields.clear();
        Repeat::Clear();
        g_seen.clear();
        g_pick.clear();
        g_backoff.clear();
        g_attempts.clear();
        g_refusals.clear();
        g_retired.clear();
        g_retiredWhy.clear();
        g_last       = {};
        g_orphanWait = 0.0f;
        g_classWait  = 0.0f;
        g_lastPre.clear();
        g_gateRefused.clear();
        g_idle.clear();
        g_doneSaid = false;
        g_devEntries.clear();   // card C5c: applied once per load
        g_devParsed         = false;
        g_devWaited         = 0.0f;
        g_devWarnedWait     = false;
        g_devWarnedInactive = false;
        ClearTestState();
        std::vector<RE::FormID> exclusiveEnded;   // F7: the OFF line for every follower whose exclusive episode this ends (logged after g_mx)
        std::unique_lock lk(g_mx);
        for (const auto& [fid, rows] : g_runRows) if (!rows.empty()) exclusiveEnded.push_back(fid);
        g_results.clear();
        g_ledger.clear();
        g_classSnaps.clear();
        g_runRows.clear();
        g_gatedNoted.clear();
        g_spawnRef.clear();
        g_spawnMore.clear();
        g_classOrphans.store(false);
        g_acks.clear();
        g_resetGeneration       = 0;
        g_orphanCleanupInFlight = false;
        g_afterLoad             = true;
        lk.unlock();
        for (const auto fid : exclusiveEnded)
            spdlog::info("[selftest] exclusive {:08X}: OFF (load/revert clear): his own rows, IAUS and logistics act again", fid);
    }

}
