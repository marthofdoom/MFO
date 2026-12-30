#pragma once
// INTERNAL to native/selftest/ (dev builds only): foe.probe's script and sampler (FoeProbe.cpp). The ONE foe the test spawned is steered through
// Harbinger (apmf/DevFoe.h) and he and the follower under test are read each frame by Measure.cpp's main-thread sampler: [probe-*] lines,
// steered=1 on every one (Docs/SELFTEST.md section 17). The tests: TestsFoeProbe.cpp. The plan and the pure rules: FoeProbeCalc.h.
#include "selftest/SelfTest_internal.h"

namespace MFO::SelfTest::FoeProbe {

    // MAIN THREAD, from the closure that spawned him (Fixtures.cpp SpawnHostile, SpawnSpec::steered).
    void Begin(std::uint32_t a_token, const std::string& a_testId, RE::FormID a_follower, RE::FormID a_foe);
    // Every way out releases every claim at once, on the caller's thread; the lines are closed on the main thread.
    void End(RE::FormID a_follower, std::string a_why);   // WORKER: the test's teardown, on every end of the run
    void OnSave();                                        // any thread: a save is being written (Record.cpp CoSave)
    void Clear();                                         // ClearAll (load / revert): main thread, pump stopped
    void FollowerStands(std::uint32_t a_token);           // WORKER: his own stand order was taken (the range probes start their distances then)

    void Sample(double a_nowMs);   // MAIN THREAD, once a frame (Measure.cpp), after the frame's hits
    struct HitIn { RE::FormID by = 0, target = 0; double t = 0.0; bool weapon = false, melee = false, blocked = false, power = false, bash = false; };
    void OnHit(const HitIn& a_hit);          // MAIN THREAD (Measure.cpp TakeHits)
    std::vector<RE::FormID> Foes();          // MAIN THREAD: the steered foe; empty = no run
    const char* Tag();                       // MAIN THREAD: " steered=1" while a run is on and shortly after it, else "" (Measure.cpp Emit)

    // What the test's step reads (WORKER). token 0 = no run.
    struct Progress {
        std::uint32_t token = 0;
        float         t = 0.0f;
        bool          over = false, counted = false;
        bool          fights = false;   // the foe is in combat
        std::string   skip;      // Harbinger refused for good: the run is SKIPPED with this
        std::string   text;      // how it ended and what it has
        bool          stillborn = false;
    };
    Progress Read();
}
