// The session's repeats of the strict movement tests (dev builds only; Repeat.h). The plan is pure (MeasureStats.h, harness-tabled);
// this file is its state and its lines.
#include "selftest/Repeat.h"
#include "selftest/MeasureStats.h"

#include <format>
#include <map>

namespace MFO::SelfTest::Repeat {

    namespace {
        using namespace Calc;
        std::map<std::string, Tally, std::less<>> g_tally;   // WORKER
        float g_saidT  = 0.0f;
        bool  g_first  = false, g_done = false;
        constexpr float kSayEverySec = 300.0f;

        float Spent() {
            float s = 0.0f;
            for (const auto& [id, t] : g_tally) s += t.sec;
            return s;
        }
        const char* Why(const RepeatRow& a_r) {
            const Tally& t = g_tally[std::string(a_r.id)];
            if (const char* why = Over(t, a_r)) return why;
            return Spent() >= kRepeatTuning.sessionSec ? "the session's time limit is used up" : nullptr;
        }
        std::string PerTest() {
            std::string out;
            for (const auto& r : kRepeat) {
                const Tally& t = g_tally[std::string(r.id)];
                const char*  w = Why(r);
                out += std::format("{}{} {}/{} (pass {}, fail {}, runs {}{})", out.empty() ? "" : "; ", r.id, t.counted, kRepeatTuning.target, t.passed,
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
        const auto* r = RepeatOf(a_id);
        return PickRank(a_id, r ? Round(g_tally[std::string(r->id)]) : 0);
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
        spdlog::info("[session] {} run over: {}/{} counted legs | {}", a_id, g_tally[a_id].counted, kRepeatTuning.target, Progress());
    }
    void Leg(const char* a_id, bool a_pass) {
        if (Is(a_id)) Calc::Leg(g_tally[a_id], a_pass);
    }
    void Give(const char* a_id, const std::string& a_why) {
        if (!Is(a_id) || g_tally[a_id].given) return;
        g_tally[a_id].given = true;
        spdlog::info("[session] {} closed: it cannot run here ({})", a_id, a_why.substr(0, 200));
    }
    std::string Progress() {
        int legs = 0, closed = 0, all = 0, share = 0;
        for (const auto& r : kRepeat) {
            const Tally& t = g_tally[std::string(r.id)];
            legs += std::min(t.counted, kRepeatTuning.target);
            const bool c = Why(r) != nullptr;
            closed += c ? 1 : 0;
            share += c ? kRepeatTuning.target : std::min(t.counted, kRepeatTuning.target);
            ++all;
        }
        return std::format("session {}% (counted legs {}/{}, {} of {} repeated tests closed, {:.0f} min of test runs)",
                           100 * share / (all * kRepeatTuning.target), legs, all * kRepeatTuning.target, closed, all, Spent() / 60.0f);
    }
    void Tick(float a_dt) {
        if (!g_first) {
            g_first = true;
            spdlog::info("[session] START: {} strict movement tests, {} counted legs each, in rounds; a test closes at {} min of runs, all close at "
                         "{} min | {}",
                         std::size(kRepeat), kRepeatTuning.target, static_cast<int>(kRepeatTuning.testSec / 60),
                         static_cast<int>(kRepeatTuning.sessionSec / 60), Progress());
        }
        if (g_done) return;
        bool open = false;
        for (const auto& r : kRepeat) open = open || Why(r) == nullptr;
        if (!open) {
            g_done = true;
            spdlog::info("[session] COMPLETE: every repeated test is through, nothing further to wait for | {} | {}", Progress(), PerTest());
            return;
        }
        if ((g_saidT += a_dt) < kSayEverySec) return;
        g_saidT = 0.0f;
        spdlog::info("[session] {} | {}", Progress(), PerTest());
    }
    void Clear() {
        g_tally.clear();
        g_saidT = 0.0f;
        g_first = g_done = false;
    }
}
