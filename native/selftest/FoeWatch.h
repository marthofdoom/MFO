#pragma once
// INTERNAL to native/selftest/ (dev builds only): foe.watch's sampler (FoeWatch.cpp). What the run's own foes do, read each frame by
// Measure.cpp's main-thread sampler and written as [foe-*] lines (Docs/SELFTEST.md section 14). PASSIVE: no engine write, no hook.
// The tests (groups, base forms, run ends): TestsFoeWatch.cpp. The pure rules: FoeWatchCalc.h.
#include "selftest/SelfTest_internal.h"

namespace MFO::SelfTest::FoeWatch {

    // MAIN THREAD, from the closure that spawned them (Fixtures.cpp SpawnHostile, SpawnSpec::natural).
    void Begin(std::uint32_t a_token, const std::string& a_testId, RE::FormID a_follower, std::vector<RE::FormID> a_foes, float a_lent, bool a_onPlayer);
    // WORKER (the test's teardown): closes the follower's run on the main thread, before the fixtures' cleanup deletes the foes.
    void End(RE::FormID a_follower, std::string a_why);
    void Sample(double a_nowMs);                 // MAIN THREAD, once a frame (Measure.cpp), after the frame's hits
    void OnHit(RE::FormID a_by, RE::FormID a_target, double a_t, bool a_weapon, bool a_blocked);   // MAIN THREAD (Measure.cpp TakeHits)
    std::vector<RE::FormID> Foes();              // MAIN THREAD: the foes of the running fight; empty = none runs
    bool On();                                   // any thread: a foe.watch fight runs
    void Clear();                                // ClearAll: main thread, pump stopped

    // What the test's step reads (WORKER). token 0 = no run.
    struct Progress {
        std::uint32_t token = 0;
        float         t = 0.0f, contactAt = -1.0f;   // seconds since the first sample
        int           foes = 0, alive = 0, events = 0, ratios = 0, stillborn = 0;   // stillborn: foes spawned dead (FoeWatchCalc.h Stillborn)
    };
    Progress Read();

    // The base forms (Skyrim.esm local ids, sorted) that fit a foe.watch group, from TestsFoeWatch.cpp's scan; a base that spawns corpses leaves it.
    // WORKER. foe.probe takes its foes from the same lists.
    std::vector<RE::FormID> BasesFor(std::string_view a_groupId);
    void                    DropBase(RE::FormID a_local);
}
