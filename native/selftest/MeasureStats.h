#pragma once
// selftest/MeasureStats.h -- the PURE parts of the Deck measuring build (Measure.cpp, the runner's repeats): the spread of a
// sample, the line budget, the repeat plan. No engine type: tools/iaus_harness/harness.cpp tables them.
// TO ADD A REPEATED TEST: a row in kRepeat. TO RETUNE: kRepeatTuning.

#include <algorithm>
#include <cstddef>
#include <string_view>
#include <vector>

namespace MFO::SelfTest::Calc {

    struct Spread { int n = 0; float mean = 0.0f, min = 0.0f, med = 0.0f, p90 = 0.0f, max = 0.0f; };
    // Nearest rank: index q * (n - 1), rounded (the same rank StrictKit::Quantile takes).
    [[nodiscard]] inline float Rank(const std::vector<float>& a_sorted, float a_q) {
        return a_sorted.empty() ? 0.0f : a_sorted[static_cast<std::size_t>(a_q * static_cast<float>(a_sorted.size() - 1) + 0.5f)];
    }
    [[nodiscard]] inline Spread SpreadOf(std::vector<float> a_v) {
        Spread s;
        if (a_v.empty()) return s;
        std::sort(a_v.begin(), a_v.end());
        float sum = 0.0f;
        for (const float v : a_v) sum += v;
        s.n    = static_cast<int>(a_v.size());
        s.mean = sum / static_cast<float>(s.n);
        s.min  = a_v.front();
        s.med  = Rank(a_v, 0.5f);
        s.p90  = Rank(a_v, 0.9f);
        s.max  = a_v.back();
        return s;
    }

    // THE LINE BUDGET (the Deck is slow and every log line is flushed): a_perSec lines a second, a_burst held over. false = drop it.
    struct LineBudget {
        float perSec = 40.0f, burst = 160.0f, have = 160.0f;
        double atSec = 0.0;
        long long dropped = 0;
        [[nodiscard]] bool Take(double a_nowSec) {
            have  = std::min(burst, have + static_cast<float>(std::max(0.0, a_nowSec - atSec)) * perSec);
            atSec = a_nowSec;
            if (have < 1.0f) { ++dropped; return false; }
            have -= 1.0f;
            return true;
        }
    };

    // ── THE OWNER'S MOVEMENT PASS RULE (2026-12-23: "anything remotely close counts"; about 500 u off is not a lot). He set off and
    // came roughly near = PASS, even if a swing or a stagger throws him off after. FAIL = no attempt, or he never came near.
    inline constexpr float kNearU = 500.0f, kThereU = 24.0f;   // kThereU: he was there already (the default arrive radius)
    inline constexpr float kTowardU = 10.0f;                   // an attempt comes at least this much closer (a first real step)
    [[nodiscard]] constexpr bool RoughlyThere(bool a_setOff, float a_startD, float a_bestD) {
        if (a_bestD > kNearU) return false;
        if (a_startD <= kThereU) return true;
        return a_setOff && a_startD - a_bestD >= kTowardU;
    }
    // A move order that ended without ever being under way gets its [no-start] line only after this long (field 2026-12-23: 16 of 17
    // lines were claims replaced after 253 to 533 ms, nearly all by strict.reorder, which replaces orders on purpose).
    inline constexpr double kNoStartLogMs = 1000.0;
    [[nodiscard]] constexpr bool NoStartWorth(double a_waitedMs) { return a_waitedMs >= kNoStartLogMs; }
    inline constexpr float kHitTailSec = 0.5f;   // a stagger's or block recoil's time, and this long after it, is not hold time

    // ── SPAWN-GATE REFUSALS of one test. A refusal is about WHERE the follower stands (a passer-by), so the count that closes a test
    // is of refusals IN A ROW: a run that starts clears it. kRefusalAll bounds the whole load.
    inline constexpr int kRefusalRow = 40;   // the 120 s backoff is per follower, not per test: 5 closed every spawn test in 4 to 8 min beside one resident NPC (review 2)
    inline constexpr int kRefusalAll = 200;
    struct Refusals { int row = 0, total = 0; };
    [[nodiscard]] constexpr bool Refused(Refusals& a_r) {   // true = close the test for this load
        ++a_r.row;
        ++a_r.total;
        return a_r.row >= kRefusalRow || a_r.total >= kRefusalAll;
    }
    constexpr void RunBegan(Refusals& a_r) { a_r.row = 0; }

    // ── HALF COVER: which of the foe's three heights a wall stops. "Behind cover" needs at least the torso; feet alone is a bump.
    inline constexpr unsigned kHidFeet = 1u, kHidTorso = 2u, kHidHead = 4u;
    [[nodiscard]] constexpr bool BehindCover(unsigned a_mask) { return (a_mask & kHidTorso) != 0; }
    [[nodiscard]] constexpr const char* HeightNames(unsigned a_mask) {
        constexpr const char* k[8] = { "none", "feet", "torso", "feet+torso", "head", "feet+head", "torso+head", "feet+torso+head" };
        return k[a_mask & 7u];
    }

    // ── A THROW IN THE SAMPLER: logged, and measuring goes on; kFaultRow frames in a row end it for the load.
    inline constexpr int kFaultRow = 10;
    struct Faults { int row = 0, total = 0; };
    [[nodiscard]] constexpr bool Faulted(Faults& a_f) {   // true = stop measuring
        ++a_f.total;
        return ++a_f.row >= kFaultRow;
    }
    constexpr void Sampled(Faults& a_f) { a_f.row = 0; }
    [[nodiscard]] constexpr bool Stopped(const Faults& a_f) { return a_f.row >= kFaultRow; }

    // ── THE IDLE PLAYER (nobody is at the pad): under this share of his health he is filled up again.
    inline constexpr float kTopUpShare = 0.4f;
    [[nodiscard]] constexpr bool NeedsTopUp(float a_health, float a_max) { return a_max > 0.0f && a_health < kTopUpShare * a_max; }

    // ── THE ON-SCREEN MESSAGES (the owner watches nothing but the screen) ──
    inline constexpr int   kSayEveryPct = 10;       // a progress message each time the session passes another tenth
    inline constexpr float kQuietDoneSec = 180.0f;  // repeats through and no run this long (longer than the 120 s refusal delay): complete
    inline constexpr float kQuietStuckSec = 600.0f; // no run this long with repeats still open: nothing more is coming
    inline constexpr float kSayEndSec = 60.0f;      // the last message again this often, he may be away when it first shows
    [[nodiscard]] constexpr bool NewStep(int& a_said, int a_pct) {
        if (a_pct / kSayEveryPct <= a_said) return false;
        a_said = a_pct / kSayEveryPct;
        return true;
    }
    enum class End { None, Complete, Stuck };
    [[nodiscard]] constexpr End EndOf(bool a_repeatsDone, float a_quietSec) {
        if (a_repeatsDone) return a_quietSec >= kQuietDoneSec ? End::Complete : End::None;
        return a_quietSec >= kQuietStuckSec ? End::Stuck : End::None;
    }

    // ── THE REPEAT PLAN (the strict movement tests, about kLegTarget counted legs each in one session) ──
    // legs: the counted legs one whole run gives; target: the counted legs asked (kLegTarget unless the row says another).
    inline constexpr int kLegTarget = 20;
    struct RepeatRow { std::string_view id; int legs; int target = kLegTarget; };
    inline constexpr RepeatRow kRepeat[] = {
        { "strict.stand_bow", 2 }, { "strict.stand_melee", 2 }, { "strict.keep", 1 }, { "strict.release", 2 }, { "strict.free", 1 },
        { "strict.goto", 4 },      { "strict.kite", 3 },        { "strict.blocked", 1 }, { "strict.run_under_order", 2 },
        { "strict.reorder", 5 },
        // foe.watch (FoeWatchCalc.h kGroups, same ids and order): a counted leg is one natural fight of about 30 s
        { "foe.watch_shield", 1, 5 }, { "foe.watch_twohand", 1, 5 }, { "foe.watch_crowd_player", 1, 5 }, { "foe.watch_crowd_follower", 1, 5 },
        { "foe.watch_flee", 1, 6 },   { "foe.watch_archer", 1, 5 },  { "foe.watch_mage_bolt", 1, 4 },    { "foe.watch_mage_stream", 1, 4 },
        { "foe.watch_draugr", 1, 4 },
        // foe.probe (FoeProbeCalc.h kProbes, same ids and order): one counted run each
        { "foe.probe_guard_shield", 1, 1 }, { "foe.probe_guard_twohand", 1, 1 }, { "foe.probe_power", 1, 1 }, { "foe.probe_pin_guard", 1, 1 },
        { "foe.probe_range_archer", 1, 1 }, { "foe.probe_range_mage", 1, 1 },
    };
    [[nodiscard]] constexpr bool IsFoeWatch(std::string_view a_id) { return a_id.starts_with("foe.watch_"); }
    struct RepeatTuning {
        int   rounds = 10;        // progress is compared in tenths of the target
        int   spareRuns = 4;      // runs allowed past twice what the target needs
        int   emptyRow = 4;       // runs in a row with no counted leg: the test is given up
        float testSec = 1800.0f;  // run time of one test, all followers
        float sessionSec = 10800.0f;   // run time of all repeated tests: no new run after it
        float foeSec = 1800.0f;        // run time of all foe.watch tests together: with the pauses between runs they stay under about 40 minutes
        bool  movement = false;        // schedule the strict.* tests: off, measured twice for hours and marth ruled the results final
    };
    inline constexpr RepeatTuning kRepeatTuning{};

    [[nodiscard]] constexpr const RepeatRow* RepeatOf(std::string_view a_id) {
        for (const auto& r : kRepeat)
            if (r.id == a_id) return &r;
        return nullptr;
    }
    // A row no run of which is ever started (closed from the start); nullptr = it is scheduled.
    [[nodiscard]] constexpr const char* Unscheduled(const RepeatRow& a_r) {
        return !kRepeatTuning.movement && a_r.id.starts_with("strict.") ? "not scheduled, its results are final" : nullptr;
    }
    struct Tally {
        int   counted = 0, passed = 0, failed = 0, runs = 0, empty = 0, atStart = 0;
        float sec = 0.0f;
        bool  given = false;   // closed by the runner (not served, blocked)
    };
    [[nodiscard]] constexpr int  MaxRuns(const RepeatRow& a_r) { return 2 * ((a_r.target + a_r.legs - 1) / a_r.legs) + kRepeatTuning.spareRuns; }
    constexpr void RunStarted(Tally& a_t) { ++a_t.runs; a_t.atStart = a_t.counted; }
    constexpr void RunRefused(Tally& a_t) { if (a_t.runs > 0) --a_t.runs; }   // the spawn gate refused it: no run happened
    constexpr void RunEnded(Tally& a_t, float a_sec) {
        a_t.sec += a_sec;
        a_t.empty = a_t.counted == a_t.atStart ? a_t.empty + 1 : 0;
    }
    // A run that gave data toward a later verdict (strict.free's first run of a pool): no counted leg, yet not an empty run. MaxRuns and
    // testSec still bound it.
    constexpr void Priming(Tally& a_t) { a_t.atStart = -1; }
    constexpr void Leg(Tally& a_t, bool a_pass) {
        ++a_t.counted;
        ++(a_pass ? a_t.passed : a_t.failed);
    }
    // THE PICK ORDER (lower first): the ray census, then magicka.direct (under two minutes), then foe.watch round by round (short, and the simulator waits for it), then the tests that make hiding searches (they end by their own attempt budget,
    // and a session stopped early still has [hide-ray] lines), then the repeats round by round, then the rest of the registry.
    inline constexpr std::string_view kEarly[] = { "run.hide", "run.hide_order", "run.step" };
    [[nodiscard]] constexpr int PickRank(std::string_view a_id, int a_round) {
        constexpr int kEarlyRank = kRepeatTuning.rounds + 3;   // after every round of foe.watch
        if (a_id == "dev.ray_census") return 0;
        if (a_id == "magicka.direct") return 1;
        if (IsFoeWatch(a_id)) return 2 + a_round;
        if (a_id.starts_with("foe.probe_")) return kEarlyRank - 1;   // the steered fights: after the natural ones
        for (const auto e : kEarly)
            if (a_id == e) return kEarlyRank;
        return RepeatOf(a_id) ? kEarlyRank + 1 + a_round : kEarlyRank + 2 + kRepeatTuning.rounds;
    }
    // Why no further run starts; nullptr = it may. Every direction is bounded: legs, runs, empty runs in a row, seconds.
    [[nodiscard]] constexpr const char* Over(const Tally& a_t, const RepeatRow& a_r) {
        if (a_t.counted >= a_r.target) return "the target of counted legs is reached";
        if (a_t.given) return "it cannot run here";
        if (a_t.runs >= MaxRuns(a_r)) return "its limit of runs is used up";
        if (a_t.empty >= kRepeatTuning.emptyRow) return "too many runs in a row with no counted leg";
        if (a_t.sec >= kRepeatTuning.testSec) return "its time limit is used up";
        return nullptr;
    }
    // Rounds: the test furthest behind goes first, so a session that ends early has numbers for every test.
    [[nodiscard]] constexpr int Round(const Tally& a_t, int a_target = kLegTarget) {
        return std::min(a_t.counted, a_target) * kRepeatTuning.rounds / a_target;
    }
}
