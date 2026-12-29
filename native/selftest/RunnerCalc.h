#pragma once
// selftest/RunnerCalc.h -- the PURE half of the runner's idle report (Runner.cpp ReportIdle). No engine type:
// tools/iaus_harness/probe_rows.cpp tables it.
#include <algorithm>
#include <iterator>
#include <string_view>

namespace MFO::SelfTest {

    // A precondition answer that passes by itself or with ordinary play: the test WAITS. Any other answer names something
    // the runner cannot get (a spell, a record, a switch): the test is BLOCKED. A new transient answer is a row here.
    [[nodiscard]] inline bool Waits(std::string_view a_why) {
        static constexpr std::string_view kWaits[] = {
            "5 s in the party", "the follower loaded", "the follower on foot", "out of combat", "the follower out of combat",
            "the player out of combat", "the player near the follower", "waiting for", "held:", "the follower in the party for",
            "the self-test hit sink", "the main-thread", "no other summon run", "no summoned", "a middle-high",
            "his active effects", "a readable list", "a Progression record (reading", "a captured HMS record (reading",
            "a CAPTURED HMS record (not adopted yet",
            "no fight going on", "no other follower measuring", "a player HMS sample",
        };
        return std::any_of(std::begin(kWaits), std::end(kWaits), [&](std::string_view w) { return a_why.starts_with(w); });
    }

}
