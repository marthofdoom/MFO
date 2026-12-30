// The session's repeats of the strict movement tests (dev builds only; Repeat.h). The plan is pure (MeasureStats.h, harness-tabled);
// this file is its state and its lines.
#include "selftest/Repeat.h"
#include "selftest/MeasureStats.h"
#include "selftest/ProbeList.h"
#include "selftest/SelfTest_internal.h"   // StrictKit::Toast

#include <format>
#include <map>

namespace MFO::SelfTest::Repeat {

    namespace {
        using namespace Calc;
        std::map<std::string, Tally, std::less<>> g_tally;   // WORKER
        float g_saidT  = 0.0f;
        bool  g_first  = false, g_done = false;
        constexpr float kSayEverySec = 300.0f;
        int   g_step  = 0;       // tenths of the session already said on screen
        float g_quietT = 0.0f;   // game time since a run was last active
        float g_endT  = 0.0f;    // since the last end message
        End   g_end   = End::None;

        float Spent(bool a_foeWatchOnly = false) {
            float s = 0.0f;
            for (const auto& [id, t] : g_tally) s += !a_foeWatchOnly || IsFoeWatch(id) ? t.sec : 0.0f;
            return s;
        }
        const char* Why(const RepeatRow& a_r) {
            if (const char* why = Unscheduled(a_r)) return why;
            const Tally& t = g_tally[std::string(a_r.id)];
            if (const char* why = Over(t, a_r)) return why;
            if (IsFoeWatch(a_r.id) && Spent(true) >= kRepeatTuning.foeSec) return "the time limit of the foe.watch tests is used up";
            return Spent() >= kRepeatTuning.sessionSec ? "the session's time limit is used up" : nullptr;
        }
        int Percent() {
            int all = 0, share = 0;
            for (const auto& r : kRepeat) {
                if (Unscheduled(r)) continue;   // no part of this session
                const Tally& t = g_tally[std::string(r.id)];
                share += Why(r) ? r.target : std::min(t.counted, r.target);
                all += r.target;
            }
            return 100 * share / all;
        }
        // The end message: said when it first holds, then again every kSayEndSec; a run that starts takes it back.
        void SayEnd(float a_dt, bool a_running) {
            g_quietT = a_running ? 0.0f : g_quietT + a_dt;
            const End end = EndOf(g_done, g_quietT);
            g_endT += a_dt;
            if (end == End::None) { g_end = end; return; }
            const bool first = end != g_end;
            if (!first && g_endT < kSayEndSec) return;
            g_end  = end;
            g_endT = 0.0f;
            const auto text = end == End::Complete
                                  ? std::string("MFO: everything is complete. You can quit the game now.")
                                  : std::format("MFO: nothing more is running ({}% done). You can quit the game now.", Percent());
            if (first) spdlog::info("[session] END MESSAGE: {}", text);
            StrictKit::Toast(text);
        }
        std::string PerTest() {
            std::string out;
            for (const auto& r : kRepeat) {
                const Tally& t = g_tally[std::string(r.id)];
                const char*  w = Why(r);
                out += std::format("{}{} {}/{} (pass {}, fail {}, runs {}{})", out.empty() ? "" : "; ", r.id, t.counted, r.target, t.passed,
                                   t.failed, t.runs, w ? std::string(", closed: ") + w : std::string{});
            }
            return out;
        }
    }

    bool Is(const char* a_id) { return RepeatOf(a_id) != nullptr; }
    bool Closed(const char* a_id) {
        const auto* r = RepeatOf(a_id);
        return r && Why(*r) != nullptr;
    }
    int Rank(const char* a_id) {
        if (ProbeCalc::IsProbe(a_id)) return 0;   // the iaus-five probes: once each, short, before everything that repeats
        const auto* r = RepeatOf(a_id);
        return PickRank(a_id, r ? Round(g_tally[std::string(r->id)], r->target) : 0);
    }
    void Started(const char* a_id) {
        if (Is(a_id)) RunStarted(g_tally[a_id]);
    }
    void Refused(const char* a_id) {
        if (Is(a_id)) RunRefused(g_tally[a_id]);
    }
    void Ended(const char* a_id, float a_sec) {
        if (!Is(a_id)) return;
        RunEnded(g_tally[a_id], a_sec);
        spdlog::info("[session] {} run over: {}/{} counted legs | {}", a_id, g_tally[a_id].counted, RepeatOf(a_id)->target, Progress());
    }
    void Leg(const char* a_id, bool a_pass) {
        if (Is(a_id)) Calc::Leg(g_tally[a_id], a_pass);
    }
    void Priming(const char* a_id) {
        if (Is(a_id)) Calc::Priming(g_tally[a_id]);
    }
    int Runs(const char* a_id) {
        const auto it = g_tally.find(std::string_view(a_id));
        return it == g_tally.end() ? 0 : it->second.runs;
    }
    void Give(const char* a_id, const std::string& a_why) {
        if (!Is(a_id) || g_tally[a_id].given) return;
        g_tally[a_id].given = true;
        spdlog::info("[session] {} closed: it cannot run here ({})", a_id, a_why.substr(0, 200));
    }
    std::string Progress() {
        int legs = 0, asked = 0, closed = 0, all = 0;
        for (const auto& r : kRepeat) {
            if (Unscheduled(r)) continue;
            const Tally& t = g_tally[std::string(r.id)];
            legs += std::min(t.counted, r.target);
            asked += r.target;
            closed += Why(r) ? 1 : 0;
            ++all;
        }
        return std::format("session {}% (counted legs {}/{}, {} of {} repeated tests closed, {:.0f} min of test runs)",
                           Percent(), legs, asked, closed, all, Spent() / 60.0f);
    }
    void Tick(float a_dt, bool a_running) {
        SayEnd(a_dt, a_running);
        if (!g_first) {
            g_first = true;
            int scheduled = 0;
            for (const auto& r : kRepeat) scheduled += Unscheduled(r) ? 0 : 1;
            spdlog::info("[session] START: {} repeated tests (foe.watch first{}), in rounds; a test closes at {} min of runs, all close at "
                         "{} min | {}",
                         scheduled, kRepeatTuning.movement ? ", then the strict movement tests" : "; the strict movement tests are not scheduled",
                         static_cast<int>(kRepeatTuning.testSec / 60),
                         static_cast<int>(kRepeatTuning.sessionSec / 60), Progress());
            StrictKit::Toast("MFO measuring started. Leave the game running; a message says when you can quit.");
        }
        if (g_done) return;
        bool open = false;
        for (const auto& r : kRepeat) open = open || Why(r) == nullptr;
        if (!open) {
            g_done = true;
            spdlog::info("[session] COMPLETE: every repeated test is through (the other tests still run; END MESSAGE says when to quit) | {} | {}",
                         Progress(), PerTest());
            StrictKit::Toast("MFO measuring: the repeated tests are done. The other tests still run.");
            return;
        }
        if (const int pct = Percent(); NewStep(g_step, pct)) StrictKit::Toast(std::format("MFO measuring: {}% done", pct));
        if ((g_saidT += a_dt) < kSayEverySec) return;
        g_saidT = 0.0f;
        spdlog::info("[session] {} | {}", Progress(), PerTest());
    }
    void Clear() {
        g_tally.clear();
        g_saidT = 0.0f;
        g_first = g_done = false;
        g_step   = 0;
        g_quietT = g_endT = 0.0f;
        g_end    = End::None;
    }
}
