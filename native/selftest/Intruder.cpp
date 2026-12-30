// THE INTRUDER WATCH (dev builds only). marth 2026-12-08, verbatim: "Honestly its a bad rule. the tests go as long as only the intended
// entities are in combat. if anyone else joins the combat is forcefully ended until the unintended entity has moved 2500 units away".
// It replaces the neutral-creature distance gate of the spawn refusal (Tuxborn: fSneakMaxDistance 2500, x2.1 outdoors, refused every spawn).
//
// While a run with a SPAWNED foe is active, the INTENDED set is: the test follower, the run's foe(s) (IsRunSpawn), the player's party (IsPartyAligned:
// player, followers, teammates, their summons and mounts) and the summons of the foe. Every kIntruderScanSec, on the MAIN THREAD, any other
// live actor within kIntruderClearUnits of the follower or the foe whose combat target is an intended actor (or that an intended actor
// targets) is an INTRUDER: combat is stopped (Actor::StopCombat, the road Rapport.cpp's quash uses, on the main thread) on the follower, the
// foe, the intruder and every party member fighting it, and the run is HELD (the worker pauses its clock and steps). While held, any
// re-engagement is stopped again. The hold ends when the intruder is dead, disabled, unloaded, or >= kIntruderClearUnits from both the
// follower and the foe; the foe is then re-engaged the way the runner starts the fight (StartFoeCombat = the spawn's StartCombat call).
// A hold longer than the test's own timeout ends the run as RetryCant (Runner.cpp), so it can never hang.
//
// THREADS: IntruderTick / Held / TakeResumed / Note / Forget are WORKER calls; the scan body is a MainThread::Post closure (the only engine
// reads and writes). g_imx is a LEAF lock around the state map: no engine call and no other lock is taken under it. Runtime only.

#include "selftest/SelfTest_internal.h"
#include "MainThread.h"
#include "apmf/APMFBridge.h"   // review F1: IsSubstrateAnchor

#include <chrono>
#include <format>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace MFO::SelfTest {

    namespace {
        using Clock = std::chrono::steady_clock;

        // marth 2026-12-08 ruling: the unintended entity must have moved 2500 units away (from the follower AND the foe) before the test resumes.
        constexpr float kIntruderClearUnits = 2500.0f;
        constexpr auto  kIntruderScanSec    = std::chrono::milliseconds(500);

        struct State {
            std::uint32_t token    = 0;
            bool          inFlight = false;
            Clock::time_point nextScan{};
            bool          held     = false;
            bool          resumed  = false;
            RE::FormID    intruder = 0;
            std::string   name;
            std::string   test;
            Clock::time_point heldSince{};
            float         heldTotal = 0.0f;   // seconds of FINISHED holds this run token (review F2: the timeout is the total, not per hold)
        };
        std::mutex                           g_imx;
        std::unordered_map<RE::FormID, State> g_intr;   // g_imx

        const char* NameOr(RE::Actor* a) {
            const char* n = a ? a->GetName() : nullptr;
            return (n && *n) ? n : "(unnamed)";
        }

        bool Live(RE::Actor* a) { return a && !a->IsDead() && !a->IsDisabled(); }

        // MAIN THREAD. One scan for one run.
        void ScanBody(RE::FormID a_follower, std::uint32_t a_token, RE::FormID a_foeId, std::string a_test) {
            auto* fol = RE::TESForm::LookupByID<RE::Actor>(a_follower);
            auto* foe = a_foeId ? RE::TESForm::LookupByID<RE::Actor>(a_foeId) : nullptr;
            if (foe && !Live(foe)) foe = nullptr;

            bool       held = false;
            RE::FormID heldId = 0;
            Clock::time_point heldSince{};
            std::string heldName;
            {
                std::lock_guard lk(g_imx);
                auto it = g_intr.find(a_follower);
                if (it == g_intr.end() || it->second.token != a_token) return;   // the run ended meanwhile
                held = it->second.held; heldId = it->second.intruder; heldSince = it->second.heldSince; heldName = it->second.name;
            }
            auto release = [&](RE::FormID a_nowHeld, const std::string& a_name, bool a_nowIsHeld, bool a_resumed) {
                std::lock_guard lk(g_imx);
                auto it = g_intr.find(a_follower);
                if (it == g_intr.end() || it->second.token != a_token) return;
                it->second.inFlight = false;
                it->second.nextScan = Clock::now() + kIntruderScanSec;
                it->second.held     = a_nowIsHeld;
                if (a_resumed) {
                    it->second.resumed = true;
                    it->second.heldTotal += std::chrono::duration<float>(Clock::now() - it->second.heldSince).count();
                }
                if (a_nowIsHeld) { it->second.intruder = a_nowHeld; it->second.name = a_name; }
            };
            if (!fol || !Live(fol)) { release(0, {}, false, false); return; }

            auto isCommandedByFoe = [&](RE::Actor* x) {
                auto cmd = x->GetCommandingActor();
                return cmd && (cmd.get() == foe || IsRunSpawn(cmd->GetFormID()));
            };
            // review F1: Harbinger's substrate anchor is never an intruder (our own OOC cast target)
            auto intended = [&](RE::Actor* x) { return x == fol || (x && APMFBridge::IsSubstrateAnchor(x->GetFormID())) || x == foe || (x && IsRunSpawn(x->GetFormID())) || IsPartyAligned(fol, x) || isCommandedByFoe(x); };

            std::vector<RE::Actor*> all;
            if (auto* pl = RE::ProcessLists::GetSingleton()) {
                pl->ForEachHighActor([&](RE::Actor* a) {
                    if (a && Live(a)) all.push_back(a);
                    return RE::BSContainer::ForEachResult::kContinue;
                });
            }
            auto closeTo = [&](RE::Actor* x) {
                return x->GetPosition().GetDistance(fol->GetPosition()) < kIntruderClearUnits ||
                       (foe && x->GetPosition().GetDistance(foe->GetPosition()) < kIntruderClearUnits);
            };
            // review F3: a combat target only counts while the actor reading it is in combat (the handle can outlive StopCombat)
            auto targetOf = [](RE::Actor* x) { return x->IsInCombat() ? x->GetActorRuntimeData().currentCombatTarget.get() : RE::NiPointer<RE::Actor>{}; };

            // Intruders: a non-intended live actor near the fight whose target is intended, or that an intended actor targets.
            std::vector<RE::Actor*> intruders;
            auto addIntruder = [&](RE::Actor* x) {
                if (!x || !Live(x) || intended(x) || !closeTo(x)) return;
                for (auto* y : intruders) if (y == x) return;
                intruders.push_back(x);
            };
            for (auto* x : all) {
                auto t = targetOf(x);
                if (intended(x)) addIntruder(t.get());                       // an intended actor fights it
                else if (t && intended(t.get())) addIntruder(x);             // it fights an intended actor
            }
            {   // the follower and foe are not always in the high set's list order; their targets count too
                if (auto t = targetOf(fol)) addIntruder(t.get());
                if (foe) if (auto t = targetOf(foe)) addIntruder(t.get());
            }

            // Everyone to stop: the follower, the foe, every intruder, and every party member (not the player) fighting an intruder.
            auto stopAll = [&]() {
                auto stop = [](RE::Actor* x) { if (x && x->IsInCombat()) x->StopCombat(); };
                auto* player = RE::PlayerCharacter::GetSingleton();
                stop(fol);
                stop(foe);
                for (auto* x : all)
                    if (x != foe && IsRunSpawn(x->GetFormID())) stop(x);   // the further foes of a foe.watch run
                for (auto* i : intruders) {
                    stop(i);
                    for (auto* x : all) {
                        if (x == player || x == i || !intended(x) || x == fol || x == foe) continue;
                        auto t = targetOf(x);
                        if (t && t.get() == i) stop(x);
                    }
                }
            };

            if (held) {
                auto* ia = RE::TESForm::LookupByID<RE::Actor>(heldId);
                std::string reason;
                if (!ia) reason = "unloaded";
                else if (ia->IsDead()) reason = "dead";
                else if (ia->IsDisabled()) reason = "disabled";
                else if (!closeTo(ia)) reason = std::format("moved {:.0f}+ units away", kIntruderClearUnits);
                if (!reason.empty()) {
                    const float secs = std::chrono::duration<float>(Clock::now() - heldSince).count();
                    spdlog::info("[selftest] INTRUDER {:08X} cleared ({}) after {:.0f} s: {} resumes", heldId, reason, secs, a_test);
                    if (foe) StartFoeCombat(foe, fol);   // the runner's own fight start; the run's grace window covers the walk-up
                    release(0, {}, false, true);
                    return;
                }
                bool tracked = false;
                for (auto* i : intruders) if (i == ia) tracked = true;
                if (!tracked && ia) intruders.push_back(ia);   // keep it in the stop set even if it is not targeting right now
                stopAll();                                      // re-stop whatever re-engaged while held
                release(heldId, heldName, true, false);
                return;
            }

            if (!intruders.empty()) {
                auto* i = intruders.front();
                const std::string name = NameOr(i);
                spdlog::info("[selftest] INTRUDER {} {:08X} joined {}: combat stopped, test held until it is {:.0f}+ units away", name, i->GetFormID(), a_test,
                             kIntruderClearUnits);
                {   // review F4: publish held BEFORE stopping combat, so the worker never sees "fight over" with held still false
                    std::lock_guard lk(g_imx);
                    auto it = g_intr.find(a_follower);
                    if (it != g_intr.end() && it->second.token == a_token) {
                        it->second.heldSince = Clock::now();
                        it->second.held      = true;
                        it->second.intruder  = i->GetFormID();
                        it->second.name      = name;
                    }
                }
                stopAll();
                release(i->GetFormID(), name, true, false);
                return;
            }
            release(0, {}, false, false);
        }
    }

    void IntruderTick(RE::FormID a_follower, std::uint32_t a_token, RE::FormID a_foe, const char* a_testId) {
        {
            std::lock_guard lk(g_imx);
            auto& st = g_intr[a_follower];
            if (st.token != a_token) { st = State{}; st.token = a_token; }
            if (st.inFlight || Clock::now() < st.nextScan) return;
            st.inFlight = true;
            st.test     = a_testId ? a_testId : "";
        }
        MainThread::Post([a_follower, a_token, a_foe, test = std::string(a_testId ? a_testId : "")]() { ScanBody(a_follower, a_token, a_foe, test); });
    }

    bool IntruderHeld(RE::FormID a_follower, std::uint32_t a_token, float& a_heldSec) {
        std::lock_guard lk(g_imx);
        auto it = g_intr.find(a_follower);
        if (it == g_intr.end() || it->second.token != a_token || !it->second.held) return false;
        a_heldSec = it->second.heldTotal + std::chrono::duration<float>(Clock::now() - it->second.heldSince).count();
        return true;
    }

    bool IntruderTakeResumed(RE::FormID a_follower, std::uint32_t a_token) {
        std::lock_guard lk(g_imx);
        auto it = g_intr.find(a_follower);
        if (it == g_intr.end() || it->second.token != a_token || !it->second.resumed) return false;
        it->second.resumed = false;
        return true;
    }

    bool IntruderSeen(RE::FormID a_follower, std::uint32_t a_token) {
        std::lock_guard lk(g_imx);
        auto it = g_intr.find(a_follower);
        return it != g_intr.end() && it->second.token == a_token && (it->second.held || it->second.heldTotal > 0.0f);
    }

    std::string IntruderNote(RE::FormID a_follower) {
        std::lock_guard lk(g_imx);
        auto it = g_intr.find(a_follower);
        return it == g_intr.end() ? std::string{} : std::format("{} {:08X}", it->second.name, it->second.intruder);
    }

    void IntruderForget(RE::FormID a_follower) {
        std::lock_guard lk(g_imx);
        if (a_follower == 0) g_intr.clear();
        else g_intr.erase(a_follower);
    }

}
