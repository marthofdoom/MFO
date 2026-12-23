#pragma once
// INTERNAL to native/selftest/ (dev builds only): the Deck measuring part (Measure.cpp; Docs/SELFTEST.md section 13).
// PASSIVE: it reads actors on the main thread and writes log lines. It changes no decision, no movement and nothing saved.
#include "selftest/SelfTest_internal.h"

namespace MFO::SelfTest::Measure {

    void Tick();          // WORKER (Runner.cpp Tick): keeps the per-frame main-thread sampler posted
    void Clear();         // ClearAll (main thread, pump stopped): every per-load record forgotten
    void RegisterSink();  // MAIN THREAD (RegisterSinks' posted closure): the passive TESHitEvent sink

}
