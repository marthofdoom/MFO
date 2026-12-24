#pragma once
// INTERNAL to native/selftest/ (dev builds only): foe.watch and the strict movement tests run again and again in one session, until each has
// its counted legs (MeasureStats.h kRepeat / kRepeatTuning; Docs/SELFTEST.md section 13).
// WORKER ONLY, per load: nothing is persisted (a load starts the count again).
#include "PCH.h"

#include <string>

namespace MFO::SelfTest::Repeat {

    bool Is(const char* a_id);                              // a repeated test (a kRepeat row)
    bool Closed(const char* a_id);                          // no further run of it starts this load
    int  Rank(const char* a_id);                            // pick order (MeasureStats.h PickRank): the census, foe.watch, the hiding tests, the repeats, the rest
    void Started(const char* a_id);
    void Refused(const char* a_id);                         // the spawn gate refused the run that Started counted
    int  Runs(const char* a_id);                            // runs started this load (0 for a test that is no repeat)
    void Ended(const char* a_id, float a_sec);
    void Leg(const char* a_id, bool a_pass);                // one counted leg (TestsStrict.cpp / TestsStrictOrders.cpp)
    void Priming(const char* a_id);                         // a run with data but no verdict yet: not an empty run
    void Give(const char* a_id, const std::string& a_why);  // it cannot run here (not served, BLOCKED, the gate's refusal cap)
    void Tick(float a_dt, bool a_running);                  // the progress lines and on-screen messages; a_running = a test run is active
    std::string Progress();                                 // "session N% (legs a/b, c of d tests closed)"
    void Clear();

}
