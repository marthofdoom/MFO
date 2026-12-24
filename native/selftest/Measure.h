#pragma once
// INTERNAL to native/selftest/ (dev builds only): the Deck measuring part (Measure.cpp; Docs/SELFTEST.md section 13).
// PASSIVE towards the followers and their foes: it reads actors on the main thread and writes log lines. It changes no decision, no
// movement and no setting. Its ONE write is the idle player's health (SessionOn).
#include "selftest/SelfTest_internal.h"

namespace MFO::SelfTest::Measure {

    void Tick();          // WORKER (Runner.cpp Tick): keeps the per-frame main-thread sampler posted
    void Clear();         // ClearAll (main thread, pump stopped): every per-load record forgotten
    void SessionOn();     // WORKER (Runner.cpp): a follower holds the self-test rule; from now on, this load, the player is kept alive
    void RegisterSink();  // MAIN THREAD (RegisterSinks' posted closure): the passive TESHitEvent sink
    // Weapon and bash hits he landed on anyone outside the party since the load (strict.free counts these: a swing count misses combos).
    std::uint32_t LandedHits(RE::FormID a_follower);

}
